#pragma once

#include "CoreMinimal.h"
#include "Components/SceneComponent.h"
#include "Subsystems/WorldSubsystem.h"
#include "ShadeWatchComponents.generated.h"

/** A gameplay light. Can follow a native point or spot light as its immediate child.
 * Output is a normalized design signal, independent of the camera, exposure and GI. */
UCLASS(BlueprintType, ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class SHADEWATCH_API UShadeLightComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bEnabled = true;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bCastGameplayShadow = true;
    /** Inherit the parent's transform, cone, attenuation radius, visibility and on/off state. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bFollowParentLight = true;
    /** For a native light, an optional positive reference intensity scales the proxy with its dimmer. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0")) float ReferenceIntensity = 0;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0")) float Strength = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="1", Units="cm")) float RangeCm = 650;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bSpot = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0", ClampMax="89")) float InnerAngle = 25;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0", ClampMax="89")) float OuterAngle = 45;

    /** Includes cone and distance, but no occlusion trace. */
    UFUNCTION(BlueprintPure, Category="ShadeWatch")
    float UnshadowedAt(FVector Position, FVector& LightPosition) const;
protected:
    virtual void OnRegister() override;
    virtual void OnUnregister() override;
};

USTRUCT(BlueprintType)
struct SHADEWATCH_API FShadeProbe
{
    GENERATED_BODY()

    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") FName Label;
    /** Optional socket on the target's parent component. A missing socket invalidates this probe. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") FName Socket;
    /** Foot-relative for normal samples, socket-relative if Socket is set. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") FVector Offset = FVector::ZeroVector;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0")) float Weight = 1;
};

UENUM(BlueprintType)
enum class EShadeProbeStatus : uint8
{
    Missing, Outside, Blocked, Visible
};

USTRUCT(BlueprintType)
struct SHADEWATCH_API FShadeProbeResult
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") FName Label;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") EShadeProbeStatus Status = EShadeProbeStatus::Missing;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") FVector Point = FVector::ZeroVector;
    /** First blocking surface on a sight ray. Valid only for a Blocked detail. */
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") FVector OcclusionPoint = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float Brightness = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float Evidence = 0;
};

USTRUCT(BlueprintType)
struct SHADEWATCH_API FShadeReading
{
    GENERATED_BODY()

    /** Weighted fraction in the view cone with unobstructed sight. */
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float VisibleFraction = 0;
    /** Mean on visible probes only, so illuminated but hidden legs cannot reveal a head. */
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float VisibleBrightness = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float Evidence = 0;
    /** World point on the strongest visible probe. Never use it when Evidence is zero. */
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") FVector StrongestPoint = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") int32 SightRays = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") int32 LightRays = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") int32 ReusedSamples = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") int32 CappedSamples = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") int32 InvalidSamples = 0;
    /** For diagnostics only. May contain hidden coordinates. Do not forward this array to AI. */
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") TArray<FShadeProbeResult> Details;
};

/** One per (observer, target) pair. The game owns the cadence and lifetime. */
USTRUCT(BlueprintType)
struct SHADEWATCH_API FShadeMemory
{
    GENERATED_BODY()

    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float Suspicion = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") float TimeWithoutEvidence = 0;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") FVector LastSeenPoint = FVector::ZeroVector;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") bool bHasLastSeenPoint = false;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") bool bDetected = false;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") bool bJustDetected = false;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") bool bJustLost = false;
    UPROPERTY(BlueprintReadOnly, Category="ShadeWatch") bool bHasEvidence = false;
};

/** Attach at the feet. Use socket probes on a skeletal mesh, or adjust HeightScale on crouch. */
UCLASS(BlueprintType, ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class SHADEWATCH_API UShadeTargetComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UShadeTargetComponent();

    /** At most the first 12 probes are evaluated. */
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") TArray<FShadeProbe> Probes;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0.1")) float HeightScale = 1;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0", ClampMax="1")) float Ambient = .05f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch", meta=(ClampMin="0", ClampMax="8")) int32 MaxLightsPerProbe = 3;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") TEnumAsByte<ECollisionChannel> ShadowChannel = ECC_Visibility;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bComplexShadows = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch") bool bShareLightingThisFrame = true;

    UFUNCTION(BlueprintPure, Category="ShadeWatch")
    bool ProbeLocation(int32 Index, FVector& OutLocation) const;

    /** Clear after changing blockers or light properties between two observers in the SAME frame. */
    UFUNCTION(BlueprintCallable, Category="ShadeWatch")
    void InvalidateLighting();

private:
    friend class UShadeWatchSubsystem;
    struct FSample
    {
        uint64 Frame = MAX_uint64;
        uint32 Revision = 0;
        FVector At = FVector::ZeroVector;
        float Light = 0;
        float Ambient = 0;
        int32 Limit = 0;
        ECollisionChannel Channel = ECC_MAX;
        bool bComplex = false;
        bool bCapped = false;
    };
    FSample Cached[12];
};

/** World registry for light proxies. Only runs on demand. */
UCLASS(BlueprintType)
class SHADEWATCH_API UShadeWatchSubsystem : public UWorldSubsystem
{
    GENERATED_BODY()
public:
    /** Call if a shutter, light or occluder changes after a scan in the same frame. */
    UFUNCTION(BlueprintCallable, Category="ShadeWatch")
    void InvalidateAllLighting() { ++Revision; }

    float Sample(UShadeTargetComponent& Target, int32 Index, const FVector& At, FShadeReading& Tally) const;

private:
    friend class UShadeLightComponent;
    TArray<TWeakObjectPtr<UShadeLightComponent>> Lights;
    uint32 Revision = 1;
};

/** Eye transform defines the origin and forward vector. No implicit player selection or ticking. */
UCLASS(BlueprintType, ClassGroup=(AI), meta=(BlueprintSpawnableComponent))
class SHADEWATCH_API UShadeObserverComponent : public USceneComponent
{
    GENERATED_BODY()
public:
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View", meta=(ClampMin="1", Units="cm")) float RangeCm = 1750;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View", meta=(ClampMin="1", ClampMax="180")) float HalfAngle = 48;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View", meta=(ClampMin="0", Units="cm")) float CloseRevealCm = 180;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View", meta=(ClampMin="0", ClampMax="1")) float DarkVisibility = .055f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View") TEnumAsByte<ECollisionChannel> SightChannel = ECC_Visibility;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|View") bool bComplexSight = false;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0", ClampMax="0.99")) float MinimumEvidence = .12f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0.01", Units="s")) float FullNoticeSeconds = .8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0", Units="s")) float GraceSeconds = .25f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0.01", Units="s")) float ClearSeconds = 1.8f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0", ClampMax="0.99")) float ReleaseThreshold = .32f;
    UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="ShadeWatch|Alert", meta=(ClampMin="0", Units="s")) float MemorySeconds = 4;

    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="ShadeWatch")
    FShadeReading Scan(UShadeTargetComponent* Target, bool bDetails = false) const;

    /** Visualize the result of Scan with Details enabled. No additional scene queries. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="ShadeWatch|Debug", meta=(DevelopmentOnly))
    void DrawSight(const FShadeReading& Reading, float Duration = .12f) const;

    /** Decay uses only the portion of the time step past GraceSeconds. */
    UFUNCTION(BlueprintCallable, BlueprintPure=false, Category="ShadeWatch")
    void Advance(const FShadeReading& Reading, float DeltaSeconds, UPARAM(ref) FShadeMemory& Memory) const;
};
