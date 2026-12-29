#include "OneLaneGate.h"
#include "OneLanePolicy.h"

#include "CollisionQueryParams.h"
#include "CollisionShape.h"
#include "Components/CapsuleComponent.h"
#include "DrawDebugHelpers.h"
#include "Engine/OverlapResult.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"

namespace OneLane
{
    using D = EOneLaneDirection;
    using P = EOneLanePhase;
    static double Sign(D Dir) { return Dir == D::Forward ? 1.0 : -1.0; }
    static bool Side(D Dir) { return Dir == D::Forward || Dir == D::Reverse; }
    static bool Terminal(P Phase) { return Phase == P::Complete || Phase == P::Expired; }
}

UOneLaneGateComponent::UOneLaneGateComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = true;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

bool UOneLaneGateComponent::ValidOwner() const
{
    return IsRegistered() && IsValid(GetOwner()) && GetOwner()->HasAuthority() && GetWorld() &&
           GetWorld()->GetNetMode() != NM_Client;
}

bool UOneLaneGateComponent::IsLayoutValid() const
{
    const auto InRange = [](float V, float Low, float High)
    {
        return FMath::IsFinite(V) && V >= Low && V <= High;
    };
    return !GetComponentTransform().ContainsNaN() && GetUpVector().Z > .99999 &&
        GetComponentScale().Equals(FVector::OneVector, .001) &&
        InRange(AgentRadius,10.f,2000.f) && InRange(ReachRadius,3.f,AgentRadius) &&
        InRange(HalfLength,2*AgentRadius,100000.f) && InRange(SensorHalfWidth,AgentRadius,10000.f) &&
        InRange(SensorHeight,AgentRadius,10000.f) && InRange(HeightTolerance,0.f,500.f) &&
        InRange(ApproachLength,2*AgentRadius+ReachRadius,10000.f) &&
        InRange(QueueOffset,AgentRadius+ReachRadius,10000.f) &&
        InRange(Spacing,2*(AgentRadius+ReachRadius),10000.f) &&
        InRange(StallSeconds,.1f,3600.f) && InRange(FrontTimeout,0.f,3600.f) &&
        SlotsPerSide >= 1 && SlotsPerSide <= 128 && (!bCheckOccupancy ||
        (OccupantObjectType.GetValue() < ECC_MAX && FCollisionObjectQueryParams::IsValidObjectQuery(OccupantObjectType)));
}

FVector UOneLaneGateComponent::Point(double X, double Y) const
{
    return GetComponentTransform().TransformPositionNoScale(FVector(X,Y,0));
}

FVector UOneLaneGateComponent::Local(const AActor* A) const
{
    return GetComponentTransform().InverseTransformPositionNoScale(A->GetActorLocation());
}

bool UOneLaneGateComponent::AtHeight(const FVector& P) const
{
    return !P.ContainsNaN() && P.Z >= -HeightTolerance && P.Z <= SensorHeight+HeightTolerance;
}

FVector UOneLaneGateComponent::GetSlot(EOneLaneDirection Direction, int32 Index) const
{
    if(!OneLane::Side(Direction) || !IsLayoutValid()) return GetComponentLocation();
    const double S = OneLane::Sign(Direction);
    return Point(-S * (HalfLength + ApproachLength + FMath::Clamp(Index,0,SlotsPerSide-1)*Spacing), S*QueueOffset);
}

int32 UOneLaneGateComponent::IndexOf(const AActor* A) const
{
    return A ? Line.IndexOfByPredicate([A](const FTicket& T){return T.Actor.Get()==A;}) : INDEX_NONE;
}

FOneLaneGuide UOneLaneGateComponent::GetGuide(AActor* Traveler) const
{
    const int32 I = IndexOf(Traveler);
    return I == INDEX_NONE ? FOneLaneGuide{} : Line[I].Guide;
}

FOneLaneStatus UOneLaneGateComponent::GetStatus() const
{
    FOneLaneStatus Result = State;
    Result.bValidLayout = IsLayoutValid();
    Result.bOpen = bOpen;
    return Result;
}

void UOneLaneGateComponent::Phase(FTicket& T, EOneLanePhase Next, FVector Destination)
{
    using namespace OneLane;
    T.Guide.Phase = Next;
    T.Guide.bHasDestination = !Terminal(Next) && Next != P::None;
    T.Guide.Destination = Destination;
    T.Guide.QueueIndex = INDEX_NONE;
    T.Guide.bAdmitted = T.Guide.bHasDestination && Next != P::Queue;
    T.Guide.bAtFront = T.Guide.bStalled = false;
    T.NoProgress = 0;
    T.BestDistance = TNumericLimits<double>::Max();
}

void UOneLaneGateComponent::Reindex()
{
    using namespace OneLane;
    State.ForwardQueue = State.ReverseQueue = State.InFlight = 0;
    State.ActiveDirection = D::None;
    State.bStalled = false;
    for (FTicket& T : Line)
    {
        FOneLaneGuide& G = T.Guide;
        if(G.bAdmitted)
        {
            ++State.InFlight;
            State.ActiveDirection = G.Direction;
            State.bStalled |= G.bStalled;
        }
        else if(G.Phase == P::Queue)
        {
            const int32 Rank = G.Direction == D::Forward ? State.ForwardQueue++ : State.ReverseQueue++;
            if(G.QueueIndex != Rank)
            {
                T.NoProgress = 0;
                T.BestDistance = TNumericLimits<double>::Max();
            }
            G.QueueIndex = Rank;
            G.bAtFront = Rank == 0;
            const double S = Sign(G.Direction);
            G.Destination = Point(-S * (HalfLength+ApproachLength+Rank*Spacing),S*QueueOffset);
        }
    }
    State.bDrained = !State.InFlight && !State.bOccupiedByOther;
}

int32 UOneLaneGateComponent::Join(AActor* Traveler, EOneLaneDirection Direction)
{
    using namespace OneLane;
    if(!ValidOwner() || !IsLayoutValid() || !IsValid(Traveler) || !Side(Direction) ||
       Traveler->GetWorld()!=GetWorld() || Traveler->IsActorBeingDestroyed()) return 0;
    const int32 I = IndexOf(Traveler);
    if(I != INDEX_NONE)
    {
        const FOneLaneGuide& G = Line[I].Guide;
        if(!Terminal(G.Phase)) return Direction == G.Direction ? G.Ticket : 0;
    }
    const UCapsuleComponent* Body=Cast<UCapsuleComponent>(Traveler->GetRootComponent());
    if(Body && Body->GetScaledCapsuleRadius()>AgentRadius+.01f) return 0;
    const FVector At = Local(Traveler);
    if(!AtHeight(At) || At.X*Sign(Direction)>-HalfLength-AgentRadius) return 0;
    if((Direction == D::Forward ? State.ForwardQueue : State.ReverseQueue) >= SlotsPerSide) return 0;
    if(I != INDEX_NONE) Line.RemoveAt(I,1,EAllowShrinking::No);
    FTicket& T = Line.AddDefaulted_GetRef();
    T.Actor = Traveler;
    T.Guide.Ticket = NextTicket;
    NextTicket = NextTicket == MAX_int32 ? 1 : NextTicket+1;
    T.Guide.Direction = Direction;
    Phase(T,P::Queue);
    Reindex();
    return T.Guide.Ticket;
}

bool UOneLaneGateComponent::Withdraw(AActor* Traveler, int32 Ticket)
{
    const int32 I = IndexOf(Traveler);
    if(!ValidOwner() || I == INDEX_NONE || Ticket != Line[I].Guide.Ticket || Line[I].Guide.bAdmitted) return false;
    Line.RemoveAt(I,1,EAllowShrinking::No);
    Reindex();
    return true;
}

bool UOneLaneGateComponent::ReleaseIfClear(AActor* Traveler, int32 Ticket)
{
    const int32 I = IndexOf(Traveler);
    if(!ValidOwner() || !IsLayoutValid() || I==INDEX_NONE || Ticket!=Line[I].Guide.Ticket) return false;
    if(!Line[I].Guide.bAdmitted) return Withdraw(Traveler,Ticket);
    const FVector At = Local(Traveler);
    if(At.ContainsNaN() || FMath::Abs(At.X) <= HalfLength + AgentRadius || !bCheckOccupancy ||
       HasIntruder(Traveler)) return false;
    Line.RemoveAt(I,1,EAllowShrinking::No);
    Reindex();
    return true;
}

bool UOneLaneGateComponent::HasIntruder(const AActor* AlsoCheck) const
{
    if(!GetWorld() || !IsLayoutValid()) return true;
    TArray<FOverlapResult> Hits;
    const FVector Center = GetComponentLocation()+GetUpVector()*(SensorHeight*.5);
    const FCollisionShape Volume = FCollisionShape::MakeBox(FVector(HalfLength,SensorHalfWidth,SensorHeight*.5));
    const FCollisionQueryParams Params(SCENE_QUERY_STAT(OneLaneOccupancy),false);
    GetWorld()->OverlapMultiByObjectType(Hits,Center,GetComponentQuat(),
        FCollisionObjectQueryParams(OccupantObjectType),Volume,Params);
    for(const FOverlapResult& Hit : Hits)
    {
        const AActor* Other = Hit.GetActor();
        if(!Other || Other == AlsoCheck) return true;
        const int32 I = IndexOf(Other);
        if(I==INDEX_NONE || !Line[I].Guide.bAdmitted) return true;
    }
    return false;
}

bool UOneLaneGateComponent::CanCloseNow() const
{
    return !bOpen && bCheckOccupancy && ValidOwner() && IsLayoutValid() && !State.InFlight && !HasIntruder();
}

void UOneLaneGateComponent::TickComponent(float Dt, ELevelTick TickType, FActorComponentTickFunction* Tick)
{
    Super::TickComponent(Dt,TickType,Tick);
    if(ValidOwner() && IsLayoutValid() && FMath::IsFinite(Dt) && Dt > 0) Update(Dt);
}

void UOneLaneGateComponent::OnUnregister()
{
    Line.Reset();
    State = {};
    LastDirection = EOneLaneDirection::None;
    Super::OnUnregister();
}

void UOneLaneGateComponent::Update(float Dt)
{
    using namespace OneLane;
    Line.RemoveAll([Dt](FTicket& T)
    {
        return !T.Actor.IsValid() || (Terminal(T.Guide.Phase) && (T.AgeAfterResult+=Dt) > 8.f);
    });
    Reindex();
    bool bGap = true;
    for(FTicket& T : Line)
    {
        FOneLaneGuide& G = T.Guide;
        if(Terminal(G.Phase)) continue;
        const AActor* A = T.Actor.Get();
        const FVector At = Local(A);
        const bool bValid = AtHeight(At);
        const double S = Sign(G.Direction);
        const double Along = S*At.X;
        const double Dist = bValid ? FVector::Dist2D(A->GetActorLocation(),G.Destination) : TNumericLimits<double>::Max();
        const bool bReached = Dist <= ReachRadius;
        if(bReached || Dist+2.0 < T.BestDistance)
        {
            T.BestDistance = Dist;
            T.NoProgress = 0;
        }
        else T.NoProgress += Dt;
        if(G.Phase==P::Queue)
        {
            G.WaitSeconds += Dt;
            if(G.bAtFront && !bReached && FrontTimeout>0 && T.NoProgress>=FrontTimeout)
            {
                Phase(T,P::Expired);
                ++State.Expired;
            }
            continue;
        }
        G.CrossingSeconds += Dt;
        if(G.Phase == P::Align && bReached)
            Phase(T,P::Traverse,Point(S*HalfLength,0));
        else if(G.Phase == P::Traverse && bReached)
            Phase(T,P::ClearExit,Point(S*(HalfLength+ApproachLength),S*QueueOffset));
        else if(G.Phase == P::ClearExit && bReached)
        {
            Phase(T,P::Complete);
            ++State.Completed;
            continue;
        }
        G.bStalled = T.NoProgress >= StallSeconds;
        if(!bValid || G.Phase == P::Align || Along < -HalfLength+Spacing) bGap = false;
    }
    State.bOccupiedByOther = bCheckOccupancy && HasIntruder();
    Reindex();
    if(!bOpen || !bGap || State.bStalled || State.bOccupiedByOther ||
        State.InFlight >= FMath::Clamp(MaxInFlight,1,32)) return;

    int32 Fwd = INDEX_NONE, Rev = INDEX_NONE;
    for(int32 I=0;I<Line.Num();++I)
    {
        const FTicket& T = Line[I];
        if(!T.Guide.bAtFront || !AtHeight(Local(T.Actor.Get())) ||
           FVector::DistSquared2D(T.Actor->GetActorLocation(),T.Guide.Destination)>FMath::Square(ReachRadius)) continue;
        (T.Guide.Direction == D::Forward ? Fwd : Rev) = I;
    }
    const int32 Next=Pick(LastDirection,State.InFlight,State.ConsecutiveGrants,BatchLimit,Fwd,Rev);
    if(Next==INDEX_NONE) return;
    FTicket& Chosen = Line[Next];
    if(LastDirection != Chosen.Guide.Direction)
    {
        if(LastDirection != D::None) ++State.TurnChanges;
        LastDirection = Chosen.Guide.Direction;
        State.ConsecutiveGrants = 0;
    }
    ++State.ConsecutiveGrants;
    ++State.Admitted;
    Phase(Chosen,P::Align,Point(-Sign(LastDirection)*HalfLength,0));
    Reindex();
}

void UOneLaneGateComponent::DrawLane(float Duration) const
{
#if ENABLE_DRAW_DEBUG
    UWorld* W = GetWorld();
    if(!W || !IsLayoutValid() || W->GetNetMode()==NM_DedicatedServer) return;
    const float Life = FMath::IsFinite(Duration) ? FMath::Clamp(Duration,0.f,30.f) : 0.f;
    const FColor Signal = (State.bOccupiedByOther || State.bStalled) ? FColor::Red :
        (!bOpen ? FColor::Orange : FColor::Green);
    DrawDebugBox(W,GetComponentLocation()+GetUpVector()*(SensorHeight*.5),FVector(HalfLength,SensorHalfWidth,SensorHeight*.5),
        GetComponentQuat(),Signal,false,Life,0,2.f);
    for(const FTicket& T:Line)
    {
        const auto& G = T.Guide;
        if(!G.bHasDestination || !T.Actor.IsValid()) continue;
        const FColor C = G.bAdmitted ? FColor::Green : FColor::Cyan;
        const FVector Goal = G.Destination + FVector(0,0,10);
        DrawDebugLine(W,T.Actor->GetActorLocation(),Goal,C,false,Life,0,2.f);
        DrawDebugSphere(W,Goal,ReachRadius,12,C,false,Life,0,1.3f);
    }
#endif
}
