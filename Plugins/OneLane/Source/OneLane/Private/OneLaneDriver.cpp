#include "OneLaneDriver.h"

#include "AIController.h"
#include "AITypes.h"
#include "GameFramework/Actor.h"
#include "GameFramework/Pawn.h"
#include "Navigation/PathFollowingComponent.h"

UOneLaneDriverComponent::UOneLaneDriverComponent()
{
    PrimaryComponentTick.bCanEverTick = true;
    PrimaryComponentTick.bStartWithTickEnabled = false;
    PrimaryComponentTick.TickGroup = TG_PrePhysics;
}

bool UOneLaneDriverComponent::BeginPassage(UOneLaneGateComponent* Gate,EOneLaneDirection Direction)
{
    APawn* Pawn = Cast<APawn>(GetOwner());
    AAIController* AI = Pawn ? Cast<AAIController>(Pawn->GetController()) : nullptr;
    if(bFollowing || !IsRegistered() || !IsValid(Gate) || !IsValid(AI) ||
       AI->GetMoveStatus()!=EPathFollowingStatus::Idle || !Gate->IsComponentTickEnabled()) return false;
    const int32 Id = Gate->Join(Pawn,Direction);
    if(!Id) return false;
    CurrentGate = Gate;
    LastGuide = Gate->GetGuide(Pawn);
    Controller = AI;
    Requests = FailedRequests = 0;
    bFollowing = true;
    bDeferredCancel = bHasDestination = bHasMove = bReportedEntry = bReportedStall = false;
    Retry = 0;
    AddTickPrerequisiteComponent(Gate);
    SetComponentTickEnabled(true);
    return true;
}

bool UOneLaneDriverComponent::BeginPassageAt(AActor* GateActor)
{
    if(!IsValid(GateActor) || !IsValid(GetOwner())) return false;
    TInlineComponentArray<UOneLaneGateComponent*> Gates(GateActor);
    if(Gates.Num()!=1 || !IsValid(Gates[0])) return false;
    const FVector Approach = GetOwner()->GetActorLocation() - Gates[0]->GetComponentLocation();
    const bool bOnLeft = FVector::DotProduct(Approach,Gates[0]->GetForwardVector()) < 0.;
    return BeginPassage(Gates[0], bOnLeft ? EOneLaneDirection::Forward : EOneLaneDirection::Reverse);
}

bool UOneLaneDriverComponent::CancelPassage()
{
    if(!bFollowing) return false;
    if(CurrentGate.IsValid())
    {
        const FOneLaneGuide Current = CurrentGate->GetGuide(GetOwner());
        if(Current.Ticket == LastGuide.Ticket)
        {
            LastGuide = Current;
            if(Current.bAdmitted)
            {
                bDeferredCancel = true;
                return true;
            }
        }
    }
    Finish(EOneLaneEnd::Cancelled);
    return true;
}

void UOneLaneDriverComponent::Finish(EOneLaneEnd Result,bool bNotify)
{
    if(!bFollowing) return;
    bFollowing = false;
    SetComponentTickEnabled(false);
    if(CurrentGate.IsValid())
    {
        RemoveTickPrerequisiteComponent(CurrentGate.Get());
        // Only release a stranded admission if its body is safely outside the passage.
        if(!CurrentGate->Withdraw(GetOwner(),LastGuide.Ticket))
            CurrentGate->ReleaseIfClear(GetOwner(),LastGuide.Ticket);
    }
    AAIController* AI = Controller.Get();
    const bool bStop = AI && bHasMove && AI->GetPawn()==GetOwner() &&
        AI->GetCurrentMoveRequestID().GetID()==MoveId && AI->GetMoveStatus()!=EPathFollowingStatus::Idle;
    const FOneLaneGuide FinishedGuide = LastGuide;
    CurrentGate.Reset();
    Controller.Reset();
    bHasMove = false;
    bDeferredCancel = false;
    if(bStop) AI->StopMovement();
    if(bNotify) OnFinished.Broadcast(Result,FinishedGuide);
}

void UOneLaneDriverComponent::EndPlay(const EEndPlayReason::Type Reason)
{
    Finish(EOneLaneEnd::Cancelled,false);
    Super::EndPlay(Reason);
}

void UOneLaneDriverComponent::TickComponent(float Dt,ELevelTick TickType,FActorComponentTickFunction* Tick)
{
    Super::TickComponent(Dt,TickType,Tick);
    if(!bFollowing) return;
    UOneLaneGateComponent* Gate = CurrentGate.Get();
    AAIController* AI = Controller.Get();
    if(!AI || AI->GetPawn()!=GetOwner()) { Finish(EOneLaneEnd::ControllerLost); return; }
    if(!Gate || !Gate->IsRegistered() || !Gate->IsComponentTickEnabled() || !Gate->IsLayoutValid()) { Finish(EOneLaneEnd::GateLost); return; }
    const FOneLaneGuide G = Gate->GetGuide(GetOwner());
    if(G.Ticket!=LastGuide.Ticket) { Finish(EOneLaneEnd::GateLost); return; }
    LastGuide = G;
    if(G.Phase == EOneLanePhase::Complete)
    {
        Finish(bDeferredCancel ? EOneLaneEnd::Cancelled : EOneLaneEnd::Completed);
        return;
    }
    if(G.Phase == EOneLanePhase::Expired){ Finish(EOneLaneEnd::Expired); return; }

    const bool bBusy = AI->GetMoveStatus()!=EPathFollowingStatus::Idle;
    if(bBusy && (!bHasMove || AI->GetCurrentMoveRequestID().GetID()!=MoveId))
    {
        Finish(EOneLaneEnd::MoveReplaced);
        return;
    }
    Retry -= Dt;
    const bool bChanged = !bHasDestination || !G.Destination.Equals(LastDestination,1.);
    const bool bNotThere = FVector::DistSquared2D(GetOwner()->GetActorLocation(),G.Destination)>
        FMath::Square(double(Gate->ReachRadius)*.85);
    if(G.bHasDestination && (bChanged || (!bBusy && bNotThere && Retry<=0)))
    {
        LastDestination = G.Destination;
        bHasDestination = true;
        Retry = .4f;
        FAIMoveRequest Move(G.Destination);
        Move.SetUsePathfinding(true).SetAllowPartialPath(false).SetProjectGoalLocation(true)
            .SetRequireNavigableEndLocation(true).SetReachTestIncludesAgentRadius(false)
            .SetReachTestIncludesGoalRadius(false).SetAcceptanceRadius(Gate->ReachRadius*.5f);
        ++Requests;
        const FPathFollowingRequestResult Started = AI->MoveTo(Move);
        if(!bFollowing || G.Ticket!=LastGuide.Ticket || !IsValid(AI)) return;
        bHasMove = Started.Code == EPathFollowingRequestResult::RequestSuccessful;
        MoveId = Started.MoveId.GetID();
        if(Started.Code == EPathFollowingRequestResult::Failed) ++FailedRequests;
    }
    if(G.bAdmitted && !bReportedEntry)
    {
        bReportedEntry = true;
        OnAdmitted.Broadcast(G);
        return;
    }
    if(!G.bStalled) bReportedStall = false;
    else if(!bReportedStall)
    {
        bReportedStall = true;
        OnStalled.Broadcast(G);
    }
}
