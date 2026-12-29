#pragma once

#include "CoreMinimal.h"
#include "Components/BoxComponent.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "PortEchoSubsystem.generated.h"

class UAudioComponent;
class USoundBase;

/** A convex acoustic cell. Use different IDs for spaces separated by a wall.
 * Adjacent boxes can share an ID only if their union is acoustically clear. */
UCLASS(BlueprintType, ClassGroup=(Audio), meta=(BlueprintSpawnableComponent))
class PORTECHO_API UPortEchoRoomComponent : public UBoxComponent
{
    GENERATED_BODY()
public:
    UPortEchoRoomComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") FName RoomId;
    /** Higher priority wins in overlapping volumes. Equal priority uses lexical ID order. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") int32 Priority = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bIncluded = true;

protected:
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
};

/** A bidirectional transmission aperture, with local Y across the door, Z up.
 * Place on the fixed frame, not the moving panel. X thickness is for editing only. */
UCLASS(BlueprintType, ClassGroup=(Audio), meta=(BlueprintSpawnableComponent))
class PORTECHO_API UPortEchoGateComponent : public UBoxComponent
{
    GENERATED_BODY()
public:
    UPortEchoGateComponent();

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") FName GateId;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") FName RoomA;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") FName RoomB;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="0", ClampMax="1")) float OpenFraction = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="0")) float OpenLossDb = 2;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="0")) float ClosedLossDb = 32;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="20", ClampMax="20000")) float OpenCutoffHz = 16000;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="20", ClampMax="20000")) float ClosedCutoffHz = 650;
    /** Set for airtight bulkheads. A closed ordinary door still leaks. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bSealWhenClosed = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bIncluded = true;

protected:
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
};

UENUM(BlueprintType)
enum class EPortEchoStatus : uint8
{
    NoRoom, Disconnected, InvalidInput, InvalidGraph, OverBudget, Found
};

/** A diagnostic/audio result, ordered from the listener to the source.
 * Do not pass this to a guard, use FPortEchoClue instead. */
USTRUCT(BlueprintType)
struct PORTECHO_API FPortEchoPath
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="PortEcho") EPortEchoStatus Status = EPortEchoStatus::NoRoom;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FName FromRoom;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FName ToRoom;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FName ArrivalGate;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FVector ApparentOrigin = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float DistanceCm = 0;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float LossDb = 0;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float Gain = 0;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float CutoffHz = 20000;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float TravelSeconds = 0;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") TArray<FVector> Points;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") TArray<FName> Gates;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") int32 VisitedStates = 0;

    bool Found() const { return Status == EPortEchoStatus::Found; }
};

/** The only payload delivered to AI. No emitter pointer or real source location across rooms. */
USTRUCT(BlueprintType)
struct PORTECHO_API FPortEchoClue
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FName Kind;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FName ArrivalGate;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FVector ApparentOrigin = FVector::ZeroVector;
    /** On the listener side of the doorway, not projected to a navigation mesh. */
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") FVector Investigate = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") float ReceivedDb = 0;
    UPROPERTY(BlueprintReadOnly, Category="PortEcho") bool bSameRoom = false;
};

DECLARE_DYNAMIC_MULTICAST_DELEGATE_OneParam(FPortEchoHeard, const FPortEchoClue&, Clue);

/** Attach to an ear socket. EmitNoise delivers one event per qualifying component. */
UCLASS(BlueprintType, ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class PORTECHO_API UPortEchoListenerComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") float ThresholdDb = 28;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bListen = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bAuthorityOnly = true;
    UPROPERTY(BlueprintAssignable, Category="PortEcho") FPortEchoHeard OnHeard;

protected:
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
};

/** World-local, game-thread only. No automatic tick and no renderer or middleware dependency. */
UCLASS(BlueprintType)
class PORTECHO_API UPortEchoSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    /** Authored gameplay falloff, not physical SPL. Positive cost keeps routes monotone. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="0.01")) float LossDbPerMeter = 1.5f;
    /** Keep the previous arrival gate if within this many dB of the best route. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="0")) float SwitchMarginDb = 1.5f;
    /** Limit on active gates per solve. Exceeding the cap never falls back to straight line. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho", meta=(ClampMin="1", ClampMax="1024")) int32 GateBudget = 128;
    /** False uses one node per gate. True samples the center and four positions on the aperture. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="PortEcho") bool bSampleApertures = true;

    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="PortEcho")
    FPortEchoPath TraceSound(FVector Source, FVector Ear, FName PreviousGate = NAME_None) const;

    /** A single traversal serves all ears. The output order matches Ears. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="PortEcho")
    void TraceMany(FVector Source, const TArray<FVector>& Ears, TArray<FPortEchoPath>& OutPaths) const;

    /** Synchronous, safe to call from an anim notify. Optional self exclusion is per owning actor. */
    UFUNCTION(BlueprintCallable, Category="PortEcho")
    int32 EmitNoise(FVector Source, float SourceDb, FName Kind, AActor* IgnoreActor = nullptr);

    /** Find the strongest audible route and return only information a guard is allowed to know. */
    UFUNCTION(BlueprintPure, Category="PortEcho")
    static bool MakeClue(const FPortEchoPath& Path, float SourceDb, float ThresholdDb, FName Kind, FPortEchoClue& Clue);

    /** Draw a diagnostic route from TraceSound or TraceMany without another traversal. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="PortEcho|Debug", meta=(DevelopmentOnly))
    void DrawSoundPath(const FPortEchoPath& Path, float Duration = 1.f) const;

    /** Plays a mono, non-looping sound at the apparent doorway. Applies attenuation exactly once. */
    UFUNCTION(BlueprintCallable, Category="PortEcho")
    UAudioComponent* PlayPath(const FPortEchoPath& Path, USoundBase* Sound, float BaseVolume = 1.0f);

    /** Only pass a dedicated non-root audio component. No route silences it. */
    UFUNCTION(BlueprintCallable, Category="PortEcho")
    static bool ApplyPath(UAudioComponent* Proxy, const FPortEchoPath& Path, float BaseVolume = 1.0f);

    /** Static checks for missing rooms, degenerate gates, invalid endpoints and duplicate gate IDs. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="PortEcho")
    bool ValidateLayout(TArray<FString>& Problems) const;

private:
    friend class UPortEchoRoomComponent;
    friend class UPortEchoGateComponent;
    friend class UPortEchoListenerComponent;
    TArray<TWeakObjectPtr<UPortEchoRoomComponent>> Rooms;
    TArray<TWeakObjectPtr<UPortEchoGateComponent>> Gates;
    TArray<TWeakObjectPtr<UPortEchoListenerComponent>> Listeners;
    int32 DispatchDepth = 0;

    void Solve(FVector Source, TConstArrayView<FVector> Ears, FName PreviousGate, bool bDetails, TArray<FPortEchoPath>& Out) const;
};
