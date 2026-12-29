#include "ShadeWatchComponents.h"
#include "Components/PointLightComponent.h"
#include "Components/SpotLightComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "EngineGlobals.h"
#include "GameFramework/Actor.h"

namespace ShadeWatch
{
    static UShadeWatchSubsystem* Get(const UActorComponent* C)
    {
        UWorld* W = C->GetWorld();
        return W ? W->GetSubsystem<UShadeWatchSubsystem>() : nullptr;
    }

    static float Safe(float Value, float Min, float Max, float Fallback)
    {
        return FMath::IsFinite(Value) ? FMath::Clamp(Value, Min, Max) : Fallback;
    }

    struct FCandidate
    {
        const UShadeLightComponent* Light = nullptr;
        FVector Origin;
        float Amount = 0;
    };
}

void UShadeLightComponent::OnRegister()
{
    Super::OnRegister();
    if (auto* S = ShadeWatch::Get(this))
    {
        S->Lights.AddUnique(this);
        S->InvalidateAllLighting();
    }
}

void UShadeLightComponent::OnUnregister()
{
    if (auto* S = ShadeWatch::Get(this))
    {
        S->Lights.RemoveSwap(this);
        S->InvalidateAllLighting();
    }
    Super::OnUnregister();
}

float UShadeLightComponent::UnshadowedAt(FVector Position, FVector& LightPosition) const
{
    LightPosition = GetComponentLocation();
    if (!bEnabled || Position.ContainsNaN() || !FMath::IsFinite(Strength) || Strength <= 0.f) return 0;
    float Power = Strength;
    float Radius = RangeCm;
    float Inner = InnerAngle, Outer = OuterAngle;
    bool bCone = bSpot;
    FVector Direction = GetForwardVector();
    if (const auto* ParentLight = bFollowParentLight ? Cast<UPointLightComponent>(GetAttachParent()) : nullptr)
    {
        if (!ParentLight->IsVisible() || ParentLight->Intensity <= 0.f) return 0;
        LightPosition = ParentLight->GetComponentLocation();
        Direction = ParentLight->GetForwardVector();
        Radius = ParentLight->AttenuationRadius;
        if (ReferenceIntensity > 0) Power *= ParentLight->Intensity / ReferenceIntensity;
        const USpotLightComponent* Spot = Cast<USpotLightComponent>(ParentLight);
        bCone = Spot != nullptr;
        if (Spot) { Inner = Spot->InnerConeAngle; Outer = Spot->OuterConeAngle; }
    }
    if (LightPosition.ContainsNaN() || !FMath::IsFinite(Radius) || Radius <= 0 || !FMath::IsFinite(Power)) return 0;
    const FVector Delta = Position - LightPosition;
    const double D2 = Delta.SizeSquared();
    const double RadiusSq = double(Radius) * Radius;
    if (D2 >= RadiusSq) return 0;
    // Smooth, bounded gameplay falloff. No dependence on light units or post processing.
    float Value = FMath::Clamp(Power, 0.f, 100.f) * FMath::Square(1.f - float(D2 / RadiusSq));
    if (bCone && D2 > 1.e-6)
    {
        Outer = ShadeWatch::Safe(Outer, .01f, 89.99f, 45);
        Inner = ShadeWatch::Safe(Inner, 0, Outer, 0);
        const float CosOuter = FMath::Cos(FMath::DegreesToRadians(Outer));
        const float CosInner = FMath::Cos(FMath::DegreesToRadians(Inner));
        const float Dot = float(Direction.Dot(Delta.GetSafeNormal()));
        if (Dot < CosOuter) return 0;
        if (CosInner > CosOuter) Value *= FMath::SmoothStep(CosOuter, CosInner, Dot);
    }
    return Value;
}

UShadeTargetComponent::UShadeTargetComponent()
{
    auto Add = [this](const TCHAR* Label, FVector Offset, float Weight)
    {
        FShadeProbe& Probe = Probes.AddDefaulted_GetRef();
        Probe.Label = Label;
        Probe.Offset = Offset;
        Probe.Weight = Weight;
    };
    Add(TEXT("Head"), FVector(0, 0, 165), .26f);
    Add(TEXT("Chest"), FVector(0, 0, 112), .31f);
    Add(TEXT("Left"), FVector(0, -23, 137), .13f);
    Add(TEXT("Right"), FVector(0, 23, 137), .13f);
    Add(TEXT("Legs"), FVector(0, 0, 50), .17f);
}

bool UShadeTargetComponent::ProbeLocation(int32 Index, FVector& OutLocation) const
{
    OutLocation = FVector::ZeroVector;
    if (!Probes.IsValidIndex(Index)) return false;
    const auto& P = Probes[Index];
    if (P.Offset.ContainsNaN()) return false;
    if (!P.Socket.IsNone())
    {
        const USceneComponent* Parent = GetAttachParent();
        if (!Parent || !Parent->DoesSocketExist(P.Socket)) return false;
        OutLocation = Parent->GetSocketTransform(P.Socket, RTS_World).TransformPosition(P.Offset);
    }
    else
    {
        FVector Local = P.Offset;
        Local.Z *= ShadeWatch::Safe(HeightScale, .1f, 10.f, 1.f);
        OutLocation = GetComponentTransform().TransformPosition(Local);
    }
    return !OutLocation.ContainsNaN();
}

void UShadeTargetComponent::InvalidateLighting()
{
    for (auto& Entry : Cached) Entry.Frame = MAX_uint64;
}

float UShadeWatchSubsystem::Sample(UShadeTargetComponent& Target, int32 Index, const FVector& At, FShadeReading& Tally) const
{
    using namespace ShadeWatch;
    check(IsInGameThread());
    if (Index < 0 || Index >= UE_ARRAY_COUNT(Target.Cached) || Target.GetWorld() != GetWorld() || At.ContainsNaN()) return 0;
    auto& Cache = Target.Cached[Index];
    const float Ambient = Safe(Target.Ambient, 0, 1, 0);
    const int32 Limit = FMath::Clamp(Target.MaxLightsPerProbe, 0, 8);
    if (Target.bShareLightingThisFrame && Cache.Frame == GFrameCounter && Cache.Revision == Revision &&
        Cache.At.Equals(At, .01) && Cache.Ambient == Ambient && Cache.Limit == Limit &&
        Cache.Channel == Target.ShadowChannel && Cache.bComplex == Target.bComplexShadows)
    {
        ++Tally.ReusedSamples;
        Tally.CappedSamples += Cache.bCapped ? 1 : 0;
        return Cache.Light;
    }
    float Brightness = Ambient;
    TArray<FCandidate, TInlineAllocator<8>> Best;
    bool bCapped = false;
    if (Brightness < 1.f && Limit > 0)
    {
        // Bounded insertion keeps storage O(K). Only candidates that could illuminate this probe compete.
        for (const auto& Weak : Lights)
        {
            const UShadeLightComponent* L = Weak.Get();
            if (!L) continue;
            FVector From;
            const float Amount = L->UnshadowedAt(At, From);
            if (Amount <= .00001f) continue;
            int32 Pos = 0;
            while (Pos < Best.Num() && (Best[Pos].Amount > Amount ||
                (Best[Pos].Amount == Amount && Best[Pos].Light->GetUniqueID() < L->GetUniqueID()))) ++Pos;
            if (Best.Num() == Limit)
            {
                bCapped = true;
                if (Pos == Limit) continue;
                Best.Pop(EAllowShrinking::No);
            }
            Best.Insert(FCandidate{L, From, Amount}, Pos);
        }
        for (const FCandidate& Test : Best)
        {
            if (Test.Light->bCastGameplayShadow && !At.Equals(Test.Origin, .01))
            {
                FCollisionQueryParams Params(SCENE_QUERY_STAT(ShadeLight), Target.bComplexShadows);
                Params.AddIgnoredActor(Target.GetOwner());
                Params.AddIgnoredActor(Test.Light->GetOwner());
                ++Tally.LightRays;
                if (GetWorld()->LineTraceTestByChannel(At, Test.Origin, Target.ShadowChannel, Params)) continue;
            }
            Brightness = FMath::Min(1.f, Brightness + Test.Amount);
            if (Brightness >= 1.f) break;
        }
    }
    Tally.CappedSamples += bCapped ? 1 : 0;
    Cache.Frame = GFrameCounter;
    Cache.Revision = Revision;
    Cache.At = At;
    Cache.Ambient = Ambient;
    Cache.Limit = Limit;
    Cache.Channel = Target.ShadowChannel;
    Cache.bComplex = Target.bComplexShadows;
    Cache.Light = Brightness;
    Cache.bCapped = bCapped;
    return Brightness;
}

FShadeReading UShadeObserverComponent::Scan(UShadeTargetComponent* Target, bool bDetails) const
{
    using namespace ShadeWatch;
    check(IsInGameThread());
    FShadeReading R;
    UWorld* W = GetWorld();
    const UShadeWatchSubsystem* S = ShadeWatch::Get(this);
    if (!IsValid(Target) || !Target->IsRegistered() || !IsRegistered() || !W || !S || W != Target->GetWorld()) return R;
    const int32 Count = FMath::Min(12, Target->Probes.Num());
    if (bDetails) R.Details.Reserve(Count);
    const FVector Eye = GetComponentLocation();
    const FVector Forward = GetForwardVector();
    const float Range = Safe(RangeCm, 1, 1.e7f, 1);
    const float Cone = Safe(HalfAngle, 1, 180, 1);
    const float Outer = FMath::Cos(FMath::DegreesToRadians(Cone));
    const float Inner = FMath::Cos(FMath::DegreesToRadians(Cone * .75f));
    const float Dark = Safe(DarkVisibility, 0, 1, 0);
    const float Close = Safe(CloseRevealCm, 0, 1.e7f, 0);
    FCollisionQueryParams Params(SCENE_QUERY_STAT(ShadeSight), bComplexSight);
    Params.AddIgnoredActor(GetOwner());
    Params.AddIgnoredActor(Target->GetOwner());
    float Denominator = 0, Best = 0;
    for (int32 I = 0; I < Count; ++I)
    {
        const FShadeProbe& P = Target->Probes[I];
        FShadeProbeResult Temp;
        FShadeProbeResult& D = bDetails ? R.Details.AddDefaulted_GetRef() : Temp;
        D.Label = P.Label;
        const float Weight = Safe(P.Weight, 0, 10000, 0);
        Denominator += Weight; // missing sockets must not increase the visible proportion
        if (Weight == 0 || !Target->ProbeLocation(I, D.Point))
        {
            if (Weight > 0) ++R.InvalidSamples;
            continue;
        }
        D.Status = EShadeProbeStatus::Outside;
        const FVector Delta = D.Point - Eye;
        const float Distance = float(Delta.Size());
        if (Distance >= Range) continue;
        const float Dot = Distance < .01f ? 1.f : FMath::Clamp(float(Forward.Dot(Delta.GetSafeNormal())), -1.f, 1.f);
        if (Dot < Outer) continue;
        if (Distance > .01f)
        {
            ++R.SightRays;
            if (bDetails)
            {
                FHitResult Hit;
                if (W->LineTraceSingleByChannel(Hit, Eye, D.Point, SightChannel, Params))
                {
                    D.Status = EShadeProbeStatus::Blocked;
                    D.OcclusionPoint = Hit.ImpactPoint;
                    continue;
                }
            }
            else if (W->LineTraceTestByChannel(Eye, D.Point, SightChannel, Params))
            {
                continue;
            }
        }
        D.Status = EShadeProbeStatus::Visible;
        D.Brightness = S->Sample(*Target, I, D.Point, R);
        const float Falloff = 1.f - FMath::SmoothStep(.28f * Range, Range, Distance);
        const float Periphery = Cone >= 179.99f ? 1.f : .35f + .65f * FMath::SmoothStep(Outer, Inner, Dot);
        const float Floor = Close <= 0 ? Dark : FMath::Lerp(1.f, Dark, FMath::SmoothStep(.35f * Close, Close, Distance));
        D.Evidence = Weight * Falloff * Periphery * FMath::Lerp(Floor, 1.f, D.Brightness);
        R.VisibleFraction += Weight;
        R.VisibleBrightness += D.Brightness * Weight;
        R.Evidence += D.Evidence;
        if (D.Evidence > Best)
        {
            R.StrongestPoint = D.Point;
            Best = D.Evidence;
        }
    }
    if (R.VisibleFraction > 0) R.VisibleBrightness /= R.VisibleFraction;
    if (Denominator > 0)
    {
        R.VisibleFraction /= Denominator;
        R.Evidence = FMath::Clamp(R.Evidence / Denominator, 0.f, 1.f);
        for (auto& D : R.Details) D.Evidence /= Denominator;
    }
    return R;
}

void UShadeObserverComponent::DrawSight(const FShadeReading& Reading, float Duration) const
{
#if ENABLE_DRAW_DEBUG
    UWorld* W = GetWorld();
    if (!W || !IsRegistered() || W->GetNetMode() == NM_DedicatedServer) return;
    const FVector Eye = GetComponentLocation();
    const float Life = ShadeWatch::Safe(Duration, 0.f, 30.f, 0.f);
    for (const FShadeProbeResult& D : Reading.Details)
    {
        if (D.Status == EShadeProbeStatus::Missing || D.Point.ContainsNaN()) continue;
        if (D.Status == EShadeProbeStatus::Outside)
        {
            DrawDebugPoint(W, D.Point, 6.f, FColor(110,125,137), false, Life);
            continue;
        }
        const bool bSeen = D.Status == EShadeProbeStatus::Visible;
        const FVector End = bSeen ? D.Point : D.OcclusionPoint;
        if (End.ContainsNaN()) continue;
        const FColor Tint = bSeen ? (D.Brightness >= .21f ? FColor(255,185,36) : FColor(38,170,255)) : FColor(255,47,76);
        DrawDebugLine(W, Eye, End, Tint, false, Life, 0, 1.5f);
        DrawDebugPoint(W, End, 10.f, Tint, false, Life);
    }
#endif
}

void UShadeObserverComponent::Advance(const FShadeReading& R, float DeltaSeconds, FShadeMemory& M) const
{
    using namespace ShadeWatch;
    M.bJustDetected = M.bJustLost = false;
    if (!FMath::IsFinite(DeltaSeconds) || DeltaSeconds <= 0) return;
    const float DT = FMath::Min(DeltaSeconds, 86400.f);
    const float Min = Safe(MinimumEvidence, 0, .99f, .12f);
    const float Value = Safe(R.Evidence, 0, 1, 0);
    M.bHasEvidence = Value > Min && !R.StrongestPoint.ContainsNaN();
    if (M.bHasEvidence)
    {
        M.TimeWithoutEvidence = 0;
        M.bHasLastSeenPoint = true;
        M.LastSeenPoint = R.StrongestPoint;
        const float Rate = (Value - Min) / ((1.f - Min) * Safe(FullNoticeSeconds, .01f, 3600.f, .8f));
        M.Suspicion = FMath::Min(1.f, M.Suspicion + DT * Rate);
        if (!M.bDetected && M.Suspicion >= 1.f - UE_KINDA_SMALL_NUMBER)
        {
            M.bDetected = M.bJustDetected = true;
            M.Suspicion = 1.f;
        }
    }
    else
    {
        const float GraceLeft = FMath::Max(0.f, Safe(GraceSeconds, 0, 3600, 0) - M.TimeWithoutEvidence);
        M.TimeWithoutEvidence = FMath::Min(86400.f, M.TimeWithoutEvidence + DT);
        M.Suspicion = FMath::Max(0.f, M.Suspicion - FMath::Max(0.f, DT - GraceLeft) / Safe(ClearSeconds, .01f, 3600.f, 1.f));
        if (M.bDetected && M.Suspicion <= Safe(ReleaseThreshold, 0, .99f, .32f))
        {
            M.bDetected = false;
            M.bJustLost = true;
        }
        if (M.TimeWithoutEvidence >= Safe(MemorySeconds, 0, 86400, 4))
        {
            M.LastSeenPoint = FVector::ZeroVector;
            M.bHasLastSeenPoint = false;
        }
    }
}
