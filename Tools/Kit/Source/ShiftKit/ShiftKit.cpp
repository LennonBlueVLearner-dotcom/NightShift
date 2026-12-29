// Test harness for UnrealEditor -game. The packaged project has no reference to this module.
#include "CoreMinimal.h"
#include "Modules/ModuleManager.h"
#include "GameFramework/Character.h"
#include "GameFramework/PlayerController.h"
#include "GameFramework/HUD.h"
#include "Components/StaticMeshComponent.h"
#include "Components/PointLightComponent.h"
#include "Components/CapsuleComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "InputKeyEventArgs.h"
#include "InputCoreTypes.h"
#include "OneLaneGate.h"
#include "PortEchoSubsystem.h"
#include "ShadeWatchComponents.h"

class FShiftKitModule final : public FDefaultGameModuleImpl
{
    FString Trial;
    FDelegateHandle Handle;
    TWeakObjectPtr<UWorld> Last;
    TWeakObjectPtr<AActor> Occupant;
    int32 Step=0;
    int32 Stage=-1;
    bool bProbed=false;
public:
    virtual void StartupModule() override
    {
        if(FParse::Value(FCommandLine::Get(),TEXT("NightTest="),Trial) && !IsRunningCommandlet())
            Handle=FWorldDelegates::OnWorldPostActorTick.AddRaw(this,&FShiftKitModule::Inspect);
    }
    virtual void ShutdownModule() override
    {
        if(Handle.IsValid()) FWorldDelegates::OnWorldPostActorTick.Remove(Handle);
    }
private:
    static bool Flag(AActor* A,FName Name)
    {
        if(const auto* Prop=FindFProperty<FBoolProperty>(A->GetClass(),Name)) return Prop->GetPropertyValue_InContainer(A);
        UE_LOG(LogTemp,Error,TEXT("NS_PROPERTY missing %s"),*Name.ToString());
        return false;
    }
    void Inspect(UWorld* World,ELevelTick Type,float Delta)
    {
        if(!World || !World->IsGameWorld() || !World->HasBegunPlay()) return;
        APlayerController* PC=World->GetFirstPlayerController();
        if(!PC) return;
        if(Last.Get()!=World)
        {
            Last=World;
            Step=0;
            ++Stage;
            UE_LOG(LogTemp,Display,TEXT("NS_STAGE %d %s HUD=%s"),Stage,*World->GetMapName(),*GetNameSafe(PC->GetHUD()));
        }
        ++Step;
        auto Key=[this,PC](int At,FKey Code,int Off=0)
        {
            const bool bDown=Step==At;
            if(bDown || Step==(Off?Off:At+2))
            {
                const bool bHandled=PC->InputKey(FInputKeyEventArgs::CreateSimulated(Code,bDown?IE_Pressed:IE_Released,bDown?1.f:0.f));
                UE_LOG(LogTemp,Display,TEXT("NS_INPUT %s %s %d"),*Code.ToString(),bDown?TEXT("down"):TEXT("up"),bHandled);
            }
        };
        if(Trial==TEXT("cut")) Key(28,EKeys::E,1020);
        if(Trial==TEXT("timed") || Trial==TEXT("early"))
        {
            // Fixed wall-of-game-time input schedule, independent of the test's frame rate.
            const double Now=World->GetTimeSeconds();
            auto Pulse=[PC,Now,Delta](double Time,EInputEvent Type)
            {
                if(Now+1.e-5>=Time && Now+1.e-5-double(Delta)<Time)
                {
                    PC->InputKey(FInputKeyEventArgs::CreateSimulated(EKeys::E,Type,Type==IE_Pressed?1.f:0.f));
                    UE_LOG(LogTemp,Display,TEXT("NS_PULSE %.4f %d"),Now,int(Type));
                }
            };
            if(Trial==TEXT("timed"))
            {
                Pulse(2.2,IE_Pressed);Pulse(6.05,IE_Released);
                Pulse(8.05,IE_Pressed);Pulse(11.9,IE_Released);
            }
            else
            {
                Pulse(.45,IE_Pressed);Pulse(8.8,IE_Released);
                Pulse(9.1,IE_Pressed);Pulse(12.1,IE_Released);
                Key(885,EKeys::SpaceBar);
            }
        }
        if(Trial==TEXT("resume"))
        {
            Key(208,EKeys::SpaceBar);  // early key should be ignored until clear
            Key(482,EKeys::E,1140);
            Key(490,EKeys::SpaceBar);
        }
        if(Trial==TEXT("cycle"))
        {
            if(Stage==0) Key(75,EKeys::Two);
            if(Stage==1) Key(75,EKeys::Three);
            if(Stage==2) Key(75,EKeys::R);
            if(Stage==3) Key(75,EKeys::Four);
            if(Stage==4) Key(75,EKeys::One);
            if(Stage==5) Key(75,EKeys::Escape);
        }
        if((Step%6)!=0) return;
        for(TActorIterator<AActor> It(World);It;++It)
        {
            AActor* A=*It;
            auto* Gate=A->FindComponentByClass<UOneLaneGateComponent>();
            if(!Gate) continue;
            auto Status=Gate->GetStatus();
            auto* Arm=A->FindComponentByClass<UStaticMeshComponent>();
            auto* Proxy=A->FindComponentByClass<UShadeLightComponent>();
            auto* Eye=A->FindComponentByClass<UShadeObserverComponent>();
            auto* Lamp=Proxy?Cast<UPointLightComponent>(Proxy->GetAttachParent()):nullptr;
            if(!Arm || !Lamp || !Eye)
            {
                if(Step==6) UE_LOG(LogTemp,Error,TEXT("NS_COMPONENT missing gate assets"));
                return;
            }
            // Add a real Pawn-channel collision shape clear of the last vehicle but inside the lane sensor.
            const bool bMovingTest=Trial==TEXT("intrusion") && Arm->GetRelativeLocation().Z<177 && Arm->GetRelativeLocation().Z>100;
            const bool bHoldTest=Trial==TEXT("occupant") && Step>=240 && Status.InFlight;
            if((bMovingTest || bHoldTest) && !Gate->bOpen && !bProbed)
            {
                Occupant=World->SpawnActor<AActor>();
                if(auto* Obstacle=Occupant.Get())
                {
                    auto* Capsule=NewObject<UCapsuleComponent>(Obstacle);
                    Obstacle->SetRootComponent(Capsule);
                    Capsule->SetCapsuleSize(14,46);
                    Capsule->SetCollisionProfileName(TEXT("Pawn"));
                    Capsule->SetCollisionEnabled(ECollisionEnabled::QueryOnly);
                    Capsule->SetCanEverAffectNavigation(false);
                    Capsule->SetWorldLocation(FVector(-197,46,55));
                    Capsule->RegisterComponent();
                    bProbed=true;
                    UE_LOG(LogTemp,Display,TEXT("NS_OCCUPANT_ENTER"));
                }
            }
            if(Occupant.IsValid() && Step>=595)
            {
                Occupant->Destroy();
                Occupant.Reset();
                UE_LOG(LogTemp,Display,TEXT("NS_OCCUPANT_EXIT"));
            }
            float MaxSuspicion=0,HighestExposure=0,HighestEvidence=0;
            for(TActorIterator<ACharacter> Actor(World);Actor;++Actor)
            {
                auto* Body=Actor->FindComponentByClass<UShadeTargetComponent>();
                if(!Body) continue;
                auto* Mem=FindFProperty<FStructProperty>(Actor->GetClass(),TEXT("WatchMemory"));
                if(!Mem || Mem->Struct!=FShadeMemory::StaticStruct())
                {
                    UE_LOG(LogTemp,Error,TEXT("NS_PROPERTY WatchMemory missing"));
                    return;
                }
                MaxSuspicion=FMath::Max(MaxSuspicion,Mem->ContainerPtrToValuePtr<FShadeMemory>(*Actor)->Suspicion);
                auto Reading=Eye->Scan(Body,false);
                HighestExposure=FMath::Max(HighestExposure,Reading.VisibleFraction);
                HighestEvidence=FMath::Max(HighestEvidence,Reading.Evidence);
            }
            const auto* Energy=FindFProperty<FDoubleProperty>(A->GetClass(),TEXT("Reserve"));
            const double Left=Energy?Energy->GetPropertyValue_InContainer(A):-1.;
            if(Left<0 || Left>8.0001) UE_LOG(LogTemp,Error,TEXT("NS_INVALID_RESERVE %.4f"),Left);
            const bool bLocked=Flag(A,TEXT("Locked"));
            const bool bPowerCut=Flag(A,TEXT("PowerCut"));
            const bool bHeard=Flag(A,TEXT("Heard"));
            const bool bLit=Lamp->IsVisible() && Lamp->Intensity>0;
            const double Z=Arm->GetRelativeLocation().Z;
            if((bLocked && (Status.InFlight || Gate->bOpen || !Gate->CanCloseNow())) ||
               Z<47.9 || Z>222.1 || (bLocked && !FMath::IsNearlyEqual(Z,48.,.5)) ||
               ((Status.InFlight || Gate->bOpen) && Z<221.5) || !Arm->IsCollisionEnabled() ||
               bLit!=(bHeard && !bPowerCut))
                UE_LOG(LogTemp,Error,TEXT("NS_INVARIANT lock=%d inflight=%d open=%d Z=%.2f lit=%d heard=%d cut=%d"),
                    bLocked,Status.InFlight,Gate->bOpen,Z,bLit,bHeard,bPowerCut);
            UE_LOG(LogTemp,Display,TEXT("NS_SAMPLE %d,%d,%d,%d,%d,%d,%d,%d,%d,%d,%.0f,%.5f,%.5f,%.5f,%.5f,%d"),
                Step,Status.Admitted,Status.Completed,Status.InFlight,bHeard,bLit,bPowerCut,Gate->bOpen,bLocked,
                Status.bOccupiedByOther,Z,HighestExposure,HighestEvidence,MaxSuspicion,Left,Occupant.IsValid());
            return;
        }
    }
};

IMPLEMENT_PRIMARY_GAME_MODULE(FShiftKitModule, ShiftKit, "ShiftKit");
