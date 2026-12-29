#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "OneLaneGate.generated.h"

/** Forward enters on local -X and leaves via +X. The gate origin is at floor height. */
UENUM(BlueprintType)
enum class EOneLaneDirection : uint8
{
    None, Forward, Reverse
};

UENUM(BlueprintType)
enum class EOneLanePhase : uint8
{
    None, Queue, Align, Traverse, ClearExit, Complete, Expired
};

USTRUCT(BlueprintType)
struct ONELANE_API FOneLaneGuide
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 Ticket = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") EOneLanePhase Phase = EOneLanePhase::None;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") EOneLaneDirection Direction = EOneLaneDirection::None;
    /** Ground point to approach. Only meaningful while bHasDestination is true. */
    UPROPERTY(BlueprintReadOnly, Category="One Lane") FVector Destination = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bHasDestination = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bAdmitted = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bAtFront = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bStalled = false;
    /** Zero is first, -1 when no longer in a queue. */
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 QueueIndex = INDEX_NONE;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") float WaitSeconds = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") float CrossingSeconds = 0;
};

USTRUCT(BlueprintType)
struct ONELANE_API FOneLaneStatus
{
    GENERATED_BODY()
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 ForwardQueue = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 ReverseQueue = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 InFlight = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 Completed = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 Admitted = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 Expired = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 TurnChanges = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 ConsecutiveGrants = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") EOneLaneDirection ActiveDirection = EOneLaneDirection::None;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bOpen = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bStalled = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bOccupiedByOther = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bValidLayout = false;
    /** Snapshot only. Close admissions first, then use CanCloseNow immediately before moving a barrier. */
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bDrained = false;
};

/**
 * One stationary, horizontal, narrow passage. Place at ground level. Turn using yaw.
 * Does not move actors, edit navigation, change collision or teleport a stalled pawn.
 * Reservations live in this component. Poll GetGuide or attach the optional AI driver.
 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ONELANE_API UOneLaneGateComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UOneLaneGateComponent();
    /** Distance from the middle to the alignment point on either side, including clearance before the rail ends. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="50",Units="cm"))
    float HalfLength = 330.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="20",Units="cm"))
    float SensorHalfWidth = 72.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="20",Units="cm"))
    float SensorHeight = 170.f;
    /** Center height of an entering pawn must be this close to the sensor's vertical span. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="0",Units="cm"))
    float HeightTolerance = 35.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="10",Units="cm"))
    float AgentRadius = 34.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="10",Units="cm"))
    float ApproachLength = 185.f;
    /** Forward queues on the +Y side and exits into +Y, reverse uses -Y. */
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="10",Units="cm"))
    float QueueOffset = 150.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="10",Units="cm"))
    float Spacing = 148.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="3",Units="cm"))
    float ReachRadius = 29.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Layout", meta=(ClampMin="1",ClampMax="128"))
    int32 SlotsPerSide = 6;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="One Lane|Rules", meta=(ClampMin="1",ClampMax="32"))
    int32 MaxInFlight = 3;
    /** Only caps the current direction while the opposite front is ready. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="One Lane|Rules", meta=(ClampMin="1",ClampMax="128"))
    int32 BatchLimit = 3;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="One Lane|Rules")
    bool bOpen = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="One Lane|Rules", meta=(ClampMin="0.1",Units="s"))
    float StallSeconds = 2.f;
    /** A stranded front expires after this many unproductive seconds. Zero disables expiry. Does not time out a crossing. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="One Lane|Rules", meta=(ClampMin="0",Units="s"))
    float FrontTimeout = 8.f;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Rules") bool bCheckOccupancy = true;
    UPROPERTY(EditAnywhere, BlueprintReadOnly, Category="One Lane|Rules")
    TEnumAsByte<ECollisionChannel> OccupantObjectType = ECC_Pawn;

    /** Idempotent on a live actor and direction. Returns zero on refusal. */
    UFUNCTION(BlueprintCallable, Category="One Lane") int32 Join(AActor* Traveler, EOneLaneDirection Direction);
    UFUNCTION(BlueprintPure, Category="One Lane") FOneLaneGuide GetGuide(AActor* Traveler) const;
    UFUNCTION(BlueprintPure, Category="One Lane") FOneLaneStatus GetStatus() const;
    UFUNCTION(BlueprintPure, Category="One Lane") bool IsLayoutValid() const;
    UFUNCTION(BlueprintPure, Category="One Lane") FVector GetSlot(EOneLaneDirection Direction, int32 Index = 0) const;
    /** Drop a waiting or completed ticket. Never revokes a live crossing. */
    UFUNCTION(BlueprintCallable, Category="One Lane") bool Withdraw(AActor* Traveler, int32 Ticket);
    /** Emergency cleanup for a stopped traveler that is physically clear on either side. */
    UFUNCTION(BlueprintCallable, Category="One Lane") bool ReleaseIfClear(AActor* Traveler, int32 Ticket);
    /** Set bOpen=false first. False if any reservation, any sensed occupant, or no sensor. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="One Lane") bool CanCloseNow() const;
    UFUNCTION(BlueprintCallable, Category="One Lane", meta=(DevelopmentOnly))
    void DrawLane(float Duration = 0.f) const;

    virtual void TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* Tick) override;
    virtual void OnUnregister() override;

private:
    struct FTicket
    {
        TWeakObjectPtr<AActor> Actor;
        FOneLaneGuide Guide;
        double BestDistance = TNumericLimits<double>::Max();
        float NoProgress = 0.f;
        float AgeAfterResult = 0.f;
    };
    TArray<FTicket> Line;
    FOneLaneStatus State;
    int32 NextTicket = 1;
    EOneLaneDirection LastDirection = EOneLaneDirection::None;
    bool ValidOwner() const;
    bool AtHeight(const FVector& P) const;
    FVector Point(double X, double Y) const;
    FVector Local(const AActor* A) const;
    int32 IndexOf(const AActor* A) const;
    bool HasIntruder(const AActor* AlsoCheck = nullptr) const;
    void Reindex();
    void Phase(FTicket& Ticket, EOneLanePhase Next, FVector Destination = FVector::ZeroVector);
    void Update(float Dt);
};
