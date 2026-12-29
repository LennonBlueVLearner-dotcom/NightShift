#pragma once
#include "CoreMinimal.h"
#include "Components/ActorComponent.h"
#include "OneLaneGate.h"
#include "OneLaneDriver.generated.h"

class AAIController;

UENUM(BlueprintType)
enum class EOneLaneEnd : uint8
{
    Completed, Cancelled, Expired, GateLost, ControllerLost, MoveReplaced
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOneLaneFinished, EOneLaneEnd, Result, FOneLaneGuide, LastGuide);
DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FOneLaneProgress, FOneLaneGuide, Guide);

/**
 * Optional adapter for a Pawn with an idle AAIController. Issues MoveTo requests only on
 * waypoint changes and retries, then stops ticking. Do not run a competing MoveTo task.
 */
UCLASS(ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class ONELANE_API UOneLaneDriverComponent : public UActorComponent
{
    GENERATED_BODY()
public:
    UOneLaneDriverComponent();
    UPROPERTY(BlueprintAssignable, Category="One Lane") FOneLaneFinished OnFinished;
    UPROPERTY(BlueprintAssignable, Category="One Lane") FOneLaneProgress OnAdmitted;
    UPROPERTY(BlueprintAssignable, Category="One Lane") FOneLaneProgress OnStalled;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bFollowing = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") bool bDeferredCancel = false;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") FOneLaneGuide LastGuide;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 Requests = 0;
    UPROPERTY(BlueprintReadOnly, Category="One Lane") int32 FailedRequests = 0;
    /** Move from the approach area into a queue. Owner must be an AI-controlled pawn. */
    UFUNCTION(BlueprintCallable, Category="One Lane") bool BeginPassage(UOneLaneGateComponent* Gate, EOneLaneDirection Direction);
    /** For placed actors. Requires exactly one gate on GateActor. The current approach determines the side. */
    UFUNCTION(BlueprintCallable, Category="One Lane") bool BeginPassageAt(AActor* GateActor);
    /** While crossing, cancellation is deferred until the exit is clear. */
    UFUNCTION(BlueprintCallable, Category="One Lane") bool CancelPassage();
    virtual void TickComponent(float Dt,ELevelTick TickType,FActorComponentTickFunction* Tick) override;
    virtual void EndPlay(const EEndPlayReason::Type Reason) override;
private:
    TWeakObjectPtr<UOneLaneGateComponent> CurrentGate;
    TWeakObjectPtr<AAIController> Controller;
    FVector LastDestination = FVector::ZeroVector;
    bool bHasDestination = false;
    bool bHasMove = false;
    bool bReportedEntry = false;
    bool bReportedStall = false;
    uint32 MoveId = 0;
    float Retry = 0;
    void Finish(EOneLaneEnd Result, bool bNotify = true);
};
