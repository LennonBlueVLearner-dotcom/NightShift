#include "PortEchoSubsystem.h"
#include "Components/AudioComponent.h"
#include "Engine/World.h"
#include "DrawDebugHelpers.h"
#include "GameFramework/Actor.h"
#include "Sound/SoundAttenuation.h"
#include "Sound/SoundBase.h"

namespace PortEcho
{
    static UPortEchoSubsystem* Get(const UActorComponent* Component)
    {
        UWorld* W = Component->GetWorld();
        return W ? W->GetSubsystem<UPortEchoSubsystem>() : nullptr;
    }

    static bool ValidPoint(const FVector& P)
    {
        return !P.ContainsNaN() && P.GetAbsMax() < 1.e13;
    }

    static bool ValidRoom(const UPortEchoRoomComponent& C)
    {
        return !C.RoomId.IsNone() && C.GetScaledBoxExtent().GetAbsMin() > .01 &&
            ValidPoint(C.GetComponentLocation()) && !C.GetComponentTransform().ContainsNaN();
    }

    static bool ValidGate(const UPortEchoGateComponent& C)
    {
        const FVector Size = C.GetScaledBoxExtent().GetAbs();
        return !C.GateId.IsNone() && !C.RoomA.IsNone() && !C.RoomB.IsNone() && C.RoomA != C.RoomB &&
            Size.Y > .01 && Size.Z > .01 && ValidPoint(C.GetComponentLocation()) &&
            !C.GetComponentTransform().ContainsNaN() && FMath::IsFinite(C.OpenFraction) &&
            FMath::IsFinite(C.OpenLossDb) && FMath::IsFinite(C.ClosedLossDb) &&
            FMath::IsFinite(C.OpenCutoffHz) && FMath::IsFinite(C.ClosedCutoffHz);
    }

    static FName Locate(const TArray<TWeakObjectPtr<UPortEchoRoomComponent>>& Rooms, const FVector& P)
    {
        FName Best;
        int32 Priority = MIN_int32;
        for (const auto& Weak : Rooms)
        {
            const auto* C = Weak.Get();
            if (!C || !C->bIncluded || !ValidRoom(*C) || C->Priority < Priority) continue;
            const FVector Local = C->GetComponentTransform().InverseTransformPosition(P).GetAbs();
            const FVector Size = C->GetUnscaledBoxExtent();
            if (Local.X <= Size.X && Local.Y <= Size.Y && Local.Z <= Size.Z &&
                (Best.IsNone() || C->Priority > Priority || C->RoomId.LexicalLess(Best)))
            {
                Best = C->RoomId;
                Priority = C->Priority;
            }
        }
        return Best;
    }

    // A state means "this aperture sample was crossed in this direction".
    // Keeping only a single best state per room would discard a more useful entry point.
    struct FArrival
    {
        FVector P;
        FName Gate, InRoom;
        double DoorLoss;
        float DoorCutoff;
        double Cost = TNumericLimits<double>::Max();
        double Length = 0;
        float Cutoff = 20000;
        int32 Parent = INDEX_NONE;
        bool bFinal = false;
    };

    struct FRoomLinks
    {
        TArray<int32, TInlineAllocator<12>> Outgoing;
        TArray<int32, TInlineAllocator<12>> Incoming;
    };

    struct FItem
    {
        double Cost;
        int32 Index;
        bool operator<(const FItem& Other) const
        {
            return Cost == Other.Cost ? Index < Other.Index : Cost < Other.Cost;
        }
    };

    static void Direct(FPortEchoPath& Out, const FVector& Source, const FVector& Ear, double Rate, bool bDetails)
    {
        Out.Status = EPortEchoStatus::Found;
        Out.ApparentOrigin = Source;
        Out.DistanceCm = float(FVector::Distance(Ear, Source));
        Out.LossDb = float(Out.DistanceCm * Rate);
        Out.Gain = FMath::Pow(10.f, -.05f * Out.LossDb);
        Out.TravelSeconds = Out.DistanceCm / 34300.f;
        if (bDetails) Out.Points = {Ear, Source};
    }
}

UPortEchoRoomComponent::UPortEchoRoomComponent()
{
    InitBoxExtent(FVector(350, 350, 180));
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
    ShapeColor = FColor(58, 195, 222);
}

UPortEchoGateComponent::UPortEchoGateComponent()
{
    InitBoxExtent(FVector(8, 85, 120));
    SetCollisionEnabled(ECollisionEnabled::NoCollision);
    SetGenerateOverlapEvents(false);
    SetCanEverAffectNavigation(false);
    ShapeColor = FColor(255, 171, 59);
}

void UPortEchoRoomComponent::OnRegister()
{
    Super::OnRegister();
    if (auto* S = PortEcho::Get(this)) S->Rooms.AddUnique(this);
}
void UPortEchoRoomComponent::OnUnregister()
{
    if (auto* S = PortEcho::Get(this)) S->Rooms.RemoveSwap(this);
    Super::OnUnregister();
}
void UPortEchoGateComponent::OnRegister()
{
    Super::OnRegister();
    if (auto* S = PortEcho::Get(this)) S->Gates.AddUnique(this);
}
void UPortEchoGateComponent::OnUnregister()
{
    if (auto* S = PortEcho::Get(this)) S->Gates.RemoveSwap(this);
    Super::OnUnregister();
}
void UPortEchoListenerComponent::OnRegister()
{
    Super::OnRegister();
    if (auto* S = PortEcho::Get(this)) S->Listeners.AddUnique(this);
}
void UPortEchoListenerComponent::OnUnregister()
{
    if (auto* S = PortEcho::Get(this)) S->Listeners.RemoveSwap(this);
    Super::OnUnregister();
}

bool UPortEchoSubsystem::ValidateLayout(TArray<FString>& Problems) const
{
    Problems.Reset();
    TSet<FName> ActiveRooms, IDs;
    for (const auto& Weak : Rooms)
    {
        const auto* C = Weak.Get();
        if (!C || !C->bIncluded) continue;
        if (PortEcho::ValidRoom(*C)) ActiveRooms.Add(C->RoomId);
        else Problems.Add(TEXT("Invalid room: ") + C->GetPathName());
    }
    if (ActiveRooms.IsEmpty()) Problems.Add(TEXT("No active rooms"));
    int32 Active = 0;
    for (const auto& Weak : Gates)
    {
        const auto* C = Weak.Get();
        if (!C || !C->bIncluded) continue;
        if (!PortEcho::ValidGate(*C)) Problems.Add(TEXT("Invalid gate: ") + C->GetPathName());
        if (!ActiveRooms.Contains(C->RoomA) || !ActiveRooms.Contains(C->RoomB))
            Problems.Add(TEXT("Missing room for gate: ") + C->GateId.ToString());
        if (IDs.Contains(C->GateId)) Problems.Add(TEXT("Duplicate GateId: ") + C->GateId.ToString());
        IDs.Add(C->GateId);
        if (!C->bSealWhenClosed || C->OpenFraction > 0) ++Active;
    }
    if (Active > FMath::Clamp(GateBudget, 1, 1024)) Problems.Add(TEXT("Gate budget exceeded"));
    return Problems.IsEmpty();
}

void UPortEchoSubsystem::Solve(FVector Source, TConstArrayView<FVector> Ears, FName PreviousGate,
    bool bDetails, TArray<FPortEchoPath>& Out) const
{
    using namespace PortEcho;
    check(IsInGameThread());
    Out.Reset(Ears.Num());
    Out.AddDefaulted(Ears.Num());
    if (Ears.IsEmpty()) return;
    if (!ValidPoint(Source) || !FMath::IsFinite(LossDbPerMeter) || !FMath::IsFinite(SwitchMarginDb))
    {
        for (auto& P : Out) P.Status = EPortEchoStatus::InvalidInput;
        return;
    }
    const double Rate = FMath::Clamp(LossDbPerMeter, .01f, 100.f) / 100.;
    const FName StartRoom = Locate(Rooms, Source);
    int32 RequiresGraph = 0;
    for (int32 I = 0; I < Ears.Num(); ++I)
    {
        FPortEchoPath& P = Out[I];
        P.FromRoom = StartRoom;
        if (!ValidPoint(Ears[I])) { P.Status = EPortEchoStatus::InvalidInput; continue; }
        P.ToRoom = Locate(Rooms, Ears[I]);
        if (StartRoom.IsNone() || P.ToRoom.IsNone()) continue;
        if (P.ToRoom == StartRoom) Direct(P, Source, Ears[I], Rate, bDetails);
        else { P.Status = EPortEchoStatus::Disconnected; ++RequiresGraph; }
    }
    if (!RequiresGraph) return;

    TMap<FName, FRoomLinks> Links;
    for (const auto& Weak : Rooms)
    {
        if (const auto* R = Weak.Get(); R && R->bIncluded && ValidRoom(*R))
            Links.FindOrAdd(R->RoomId);
    }

    TArray<const UPortEchoGateComponent*, TInlineAllocator<16>> Live;
    const int32 Budget = FMath::Clamp(GateBudget, 1, 1024);
    auto Reject = [&Out](EPortEchoStatus Status)
    {
        for (auto& P : Out) if (P.Status == EPortEchoStatus::Disconnected) P.Status = Status;
    };
    for (const auto& Weak : Gates)
    {
        const auto* G = Weak.Get();
        if (!G || !G->bIncluded || !Links.Contains(G->RoomA) || !Links.Contains(G->RoomB)) continue;
        if (!ValidGate(*G)) { Reject(EPortEchoStatus::InvalidGraph); return; }
        if (G->bSealWhenClosed && G->OpenFraction <= 0) continue;
        Live.Add(G);
        if (Live.Num() > Budget) { Reject(EPortEchoStatus::OverBudget); return; }
    }
    Live.Sort([](const UPortEchoGateComponent& A, const UPortEchoGateComponent& B)
    {
        return A.GateId.LexicalLess(B.GateId);
    });

    TArray<FArrival> States;
    States.Reserve(Live.Num() * (bSampleApertures ? 10 : 2));
    FName Last;
    for (const auto* G : Live)
    {
        if (Last == G->GateId) { Reject(EPortEchoStatus::InvalidGraph); return; }
        Last = G->GateId;
        const float A = FMath::Clamp(G->OpenFraction, 0.f, 1.f);
        const float Loss = FMath::Lerp(FMath::Clamp(G->ClosedLossDb, 0.f, 180.f), FMath::Clamp(G->OpenLossDb, 0.f, 180.f), A);
        const float Cutoff = FMath::Exp(FMath::Lerp(FMath::Loge(FMath::Clamp(G->ClosedCutoffHz,20.f,20000.f)),
            FMath::Loge(FMath::Clamp(G->OpenCutoffHz,20.f,20000.f)), A));
        const FVector Extent = G->GetScaledBoxExtent().GetAbs();
        const FVector Side = G->GetRightVector() * (Extent.Y * .8 * A);
        const FVector Up = G->GetUpVector() * (Extent.Z * .7);
        const FVector Center = G->GetComponentLocation();
        const FVector Points[] = {Center, Center + Side, Center - Side, Center + Up, Center - Up};
        auto Add = [&](const FVector& P, FName AId, FName BId)
        {
            const int32 Index = States.Add(FArrival{P, G->GateId, BId, Loss, Cutoff});
            Links.FindChecked(AId).Outgoing.Add(Index);
            Links.FindChecked(BId).Incoming.Add(Index);
        };
        for (int32 I = 0; I < (bSampleApertures && A > 0 ? 5 : 1); ++I)
        {
            Add(Points[I], G->RoomA, G->RoomB);
            Add(Points[I], G->RoomB, G->RoomA);
        }
    }

    TArray<FItem> Queue;
    Queue.Reserve(States.Num());
    auto Relax = [&](FName Room, const FVector& P, int32 Parent)
    {
        const FArrival* From = Parent == INDEX_NONE ? nullptr : &States[Parent];
        for (int32 J : Links.FindChecked(Room).Outgoing)
        {
            FArrival& S = States[J];
            if (S.bFinal || (From && S.Gate == From->Gate)) continue;
            const double Segment = FVector::Dist(S.P, P);
            const double Candidate = (From ? From->Cost : 0.) + Segment * Rate + S.DoorLoss;
            if (Candidate >= S.Cost) continue;
            S.Parent = Parent;
            S.Cost = Candidate;
            S.Length = (From ? From->Length : 0.) + Segment;
            S.Cutoff = FMath::Min(From ? From->Cutoff : 20000.f, S.DoorCutoff);
            Queue.HeapPush(FItem{Candidate, J});
        }
    };
    Relax(StartRoom, Source, INDEX_NONE);
    int32 Count = 0;
    while (!Queue.IsEmpty())
    {
        FItem Item;
        Queue.HeapPop(Item, EAllowShrinking::No);
        FArrival& S = States[Item.Index];
        if (S.bFinal) continue;
        S.bFinal = true;
        ++Count;
        Relax(S.InRoom, S.P, Item.Index);
    }

    for (int32 I = 0; I < Ears.Num(); ++I)
    {
        FPortEchoPath& P = Out[I];
        if (P.Status != EPortEchoStatus::Disconnected) continue;
        P.VisitedStates = Count;
        double Best = TNumericLimits<double>::Max();
        int32 Winner = INDEX_NONE;
        for (int32 J : Links.FindChecked(P.ToRoom).Incoming)
        {
            const FArrival& S = States[J];
            if (!S.bFinal) continue;
            const double Bias = PreviousGate == S.Gate ? FMath::Clamp(SwitchMarginDb, 0.f, 20.f) : 0.f;
            const double Score = S.Cost + Rate * FVector::Dist(Ears[I], S.P) - Bias;
            if (Score < Best) { Best = Score; Winner = J; }
        }
        if (Winner == INDEX_NONE) continue;
        const FArrival& S = States[Winner];
        const double Tail = FVector::Dist(Ears[I], S.P);
        P.Status = EPortEchoStatus::Found;
        P.ArrivalGate = S.Gate;
        P.ApparentOrigin = S.P;
        P.DistanceCm = float(S.Length + Tail);
        P.LossDb = float(S.Cost + Rate * Tail); // Bias chooses the route, never changes loudness.
        P.CutoffHz = S.Cutoff;
        P.Gain = FMath::Pow(10.f, -.05f * P.LossDb);
        P.TravelSeconds = P.DistanceCm / 34300.f;
        P.Points.Add(Ears[I]);
        if (!bDetails) continue;
        for (int32 K = Winner; K != INDEX_NONE; K = States[K].Parent)
        {
            P.Points.Add(States[K].P);
            P.Gates.Add(States[K].Gate);
        }
        P.Points.Add(Source);
    }
}

FPortEchoPath UPortEchoSubsystem::TraceSound(FVector Source, FVector Ear, FName PreviousGate) const
{
    TArray<FPortEchoPath> Paths;
    Solve(Source, MakeArrayView(&Ear, 1), PreviousGate, true, Paths);
    return MoveTemp(Paths[0]);
}

void UPortEchoSubsystem::TraceMany(FVector Source, const TArray<FVector>& Ears, TArray<FPortEchoPath>& OutPaths) const
{
    Solve(Source, Ears, NAME_None, true, OutPaths);
}

bool UPortEchoSubsystem::MakeClue(const FPortEchoPath& Path, float SourceDb, float ThresholdDb, FName Kind, FPortEchoClue& Clue)
{
    Clue = {};
    if (!Path.Found() || !FMath::IsFinite(SourceDb) || !FMath::IsFinite(ThresholdDb) ||
        !FMath::IsFinite(Path.LossDb) || SourceDb - Path.LossDb < ThresholdDb) return false;
    Clue.ReceivedDb = SourceDb - Path.LossDb;
    Clue.Kind = Kind;
    Clue.bSameRoom = Path.ArrivalGate.IsNone();
    Clue.ArrivalGate = Path.ArrivalGate;
    Clue.Investigate = Clue.ApparentOrigin = Path.ApparentOrigin;
    if (!Clue.bSameRoom && !Path.Points.IsEmpty())
    {
        const FVector TowardEar = Path.Points[0] - Path.ApparentOrigin;
        Clue.Investigate += TowardEar.GetClampedToMaxSize(85.);
    }
    return true;
}

int32 UPortEchoSubsystem::EmitNoise(FVector Source, float SourceDb, FName Kind, AActor* IgnoreActor)
{
    check(IsInGameThread());
    if (DispatchDepth >= 4 || !FMath::IsFinite(SourceDb)) return 0;
    TGuardValue<int32> DepthGuard(DispatchDepth, DispatchDepth + 1);
    TArray<FVector> Ears;
    TArray<TWeakObjectPtr<UPortEchoListenerComponent>> Snapshot;
    TArray<float> Thresholds;
    for (const auto& Weak : Listeners)
    {
        const auto* L = Weak.Get();
        if (!L || !L->bListen || !L->GetOwner() || L->GetOwner() == IgnoreActor ||
            (L->bAuthorityOnly && !L->GetOwner()->HasAuthority())) continue;
        Ears.Add(L->GetComponentLocation());
        Snapshot.Add(Weak);
        Thresholds.Add(L->ThresholdDb);
    }
    TArray<FPortEchoPath> Paths;
    Solve(Source, Ears, NAME_None, false, Paths);
    int32 Sent = 0;
    // Delegates can destroy, move, add or disable listeners. Never iterate the live registry here.
    for (int32 I = 0; I < Paths.Num(); ++I)
    {
        auto* L = Snapshot[I].Get();
        FPortEchoClue Clue;
        if (L && L->IsRegistered() && L->bListen && MakeClue(Paths[I], SourceDb, Thresholds[I], Kind, Clue))
        {
            ++Sent;
            L->OnHeard.Broadcast(Clue);
        }
    }
    return Sent;
}

void UPortEchoSubsystem::DrawSoundPath(const FPortEchoPath& Path, float Duration) const
{
#if ENABLE_DRAW_DEBUG
    UWorld* W = GetWorld();
    if (!W || !Path.Found() || W->GetNetMode() == NM_DedicatedServer) return;
    const float Life = FMath::IsFinite(Duration) ? FMath::Clamp(Duration, 0.f, 30.f) : 0.f;
    // Stored listener-first. Draw the arrows in the direction sound travels.
    const FColor Route(58,238,210);
    for (int32 I = Path.Points.Num()-1; I > 0; --I)
    {
        const FVector& A = Path.Points[I];
        const FVector& B = Path.Points[I-1];
        if (!PortEcho::ValidPoint(A) || !PortEcho::ValidPoint(B)) continue;
        if (!A.Equals(B, .01))
            DrawDebugDirectionalArrow(W, A, B, 35.f, Route, false, Life, 0, 2.f);
        DrawDebugPoint(W, B, I == 2 ? 16.f : 9.f, I == 2 ? FColor(255,175,30) : Route, false, Life);
    }
#endif
}

bool UPortEchoSubsystem::ApplyPath(UAudioComponent* Proxy, const FPortEchoPath& Path, float BaseVolume)
{
    if (!IsValid(Proxy) || (Proxy->GetOwner() && Proxy->GetOwner()->GetRootComponent() == Proxy)) return false;
    if (!Path.Found() || !PortEcho::ValidPoint(Path.ApparentOrigin) || !FMath::IsFinite(BaseVolume) ||
        !FMath::IsFinite(Path.CutoffHz) || !FMath::IsFinite(Path.Gain))
    {
        Proxy->SetVolumeMultiplier(0.f);
        return false;
    }
    Proxy->SetWorldLocation(Path.ApparentOrigin);
    // UE 5.9 setters enqueue updates for already-active voices only. Play() copies these
    // properties separately, so initialize them as well as updating any live voice.
    Proxy->bEnableLowPassFilter = true;
    Proxy->LowPassFilterFrequency = FMath::Clamp(Path.CutoffHz, 20.f, 20000.f);
    if (Proxy->IsPlaying())
    {
        Proxy->SetLowPassFilterEnabled(true);
        Proxy->SetLowPassFilterFrequency(Proxy->LowPassFilterFrequency);
    }
    Proxy->SetVolumeMultiplier(FMath::Clamp(BaseVolume, 0.f, 4.f) * FMath::Clamp(Path.Gain, 0.f, 1.f));
    return true;
}

UAudioComponent* UPortEchoSubsystem::PlayPath(const FPortEchoPath& Path, USoundBase* Sound, float BaseVolume)
{
    UWorld* W = GetWorld();
    if (!Path.Found() || !IsValid(Sound) || !W || !W->AllowAudioPlayback() || !W->GetAudioDeviceRaw() || W->GetNetMode() == NM_DedicatedServer ||
        !FMath::IsFinite(BaseVolume) || BaseVolume <= 0.f || Path.Gain <= 0.f) return nullptr;
    UAudioComponent* Proxy = NewObject<UAudioComponent>(W);
    Proxy->bAutoActivate = false;
    Proxy->bAutoDestroy = true;
    Proxy->bAllowSpatialization = true;
    FSoundAttenuationSettings Settings;
    Settings.bSpatialize = true;
    Settings.bAttenuate = false;
    Settings.bAttenuateWithLPF = false;
    Settings.bEnableOcclusion = false;
    Proxy->SetOverrideAttenuation(true);
    Proxy->SetAttenuationOverrides(Settings);
    Proxy->SetSound(Sound);
    Proxy->RegisterComponentWithWorld(W);
    if (!ApplyPath(Proxy, Path, BaseVolume)) { Proxy->DestroyComponent(); return nullptr; }
    Proxy->Play();
    return Proxy;
}
