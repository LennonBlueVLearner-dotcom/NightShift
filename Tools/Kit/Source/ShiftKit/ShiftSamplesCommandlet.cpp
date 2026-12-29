// Editor-only authoring tool. Neither the saved Blueprints nor the runtime plugins depend on ShiftKit.
#include "ShiftSamplesCommandlet.h"
#include "OneLaneDriver.h"
#include "OneLaneGate.h"
#include "PortEchoSubsystem.h"
#include "ShadeWatchComponents.h"
#include "Components/PointLightComponent.h"
#include "GameFramework/HUD.h"
#include "GameFramework/GameModeBase.h"
#include "Kismet/GameplayStatics.h"
#include "Kismet/KismetMathLibrary.h"
#include "K2Node_GetSubsystem.h"
#include "K2Node_InputKey.h"
#include "K2Node_ExecutionSequence.h"
#include "K2Node_VariableSet.h"
#include "InputCoreTypes.h"
#include "AIController.h"
#include "GameFramework/Character.h"
#include "GameFramework/CharacterMovementComponent.h"
#include "Components/CapsuleComponent.h"
#include "AssetRegistry/AssetRegistryModule.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/Blueprint.h"
#include "Engine/BlueprintGeneratedClass.h"
#include "Engine/SCS_Node.h"
#include "Engine/SimpleConstructionScript.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Kismet2/BlueprintEditorUtils.h"
#include "Kismet2/KismetEditorUtilities.h"
#include "Kismet2/CompilerResultsLog.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Kismet/KismetStringLibrary.h"
#include "K2Node_CallFunction.h"
#include "K2Node_ComponentBoundEvent.h"
#include "K2Node_Event.h"
#include "K2Node_SwitchEnum.h"
#include "K2Node_IfThenElse.h"
#include "K2Node_VariableGet.h"
#include "EdGraphSchema_K2.h"
#include "Misc/PackageName.h"
#include "Misc/Paths.h"
#include "Misc/Parse.h"
#include "UObject/SavePackage.h"
#include "UObject/UnrealType.h"

// ShiftKit.cpp registers the editor target and drives optional integration checks.

namespace ShiftKit
{
    // These assets use only native nodes, native component defaults and the engine cube.
    // No calls into this editor module will survive in the generated graphs.
    struct FGraphError { FString Message; };
    static FString Destination;
    static UClass* GateClass=nullptr;
    static UClass* HUDClass=nullptr;
    using FPin=UEdGraphPin;
    using FSchema=UEdGraphSchema_K2;
    using FCall=UK2Node_CallFunction;

    static void Dump(UEdGraphNode* N)
    {
        for (FPin* P:N->Pins)
        {
            UE_LOG(LogTemp,Display,TEXT("KIT_PIN %s %s %s"),*N->GetName(),*P->PinName.ToString(),*P->PinType.PinCategory.ToString());
        }
    }

    static FPin* Pin(UEdGraphNode* Node, FName Key)
    {
        if (FPin* P=Node->FindPin(Key)) return P;
        Dump(Node);
        throw FGraphError{FString::Printf(TEXT("KIT_MISSING %s.%s"),*Node->GetName(),*Key.ToString())};
    }

    static void Connect(FPin* A,FPin* B)
    {
        if(!GetDefault<FSchema>()->TryCreateConnection(A,B))
        {
            Dump(A->GetOwningNode());
            Dump(B->GetOwningNode());
            throw FGraphError{FString::Printf(TEXT("KIT_LINK %s -> %s"),*A->PinName.ToString(),*B->PinName.ToString())};
        }
    }
    static void Exec(UEdGraphNode* Before, UEdGraphNode* After)
    {
        Connect(Pin(Before,FSchema::PN_Then),Pin(After,FSchema::PN_Execute));
    }
    static void Literal(UEdGraphNode* N,FName Name,const FString& Text)
    {
        GetDefault<FSchema>()->TrySetDefaultValue(*Pin(N,Name),Text);
    }

    struct FSample
    {
        UPackage* Package=nullptr;
        UBlueprint* BP=nullptr;
        UEdGraph* Graph=nullptr;
        USCS_Node* Root=nullptr;
        FString Filename;

        bool Start(const FString& Name, UClass* Parent=AActor::StaticClass())
        {
            const FString PackageName=TEXT("/Game/NightShift/")+Name;
            Filename=FPaths::Combine(Destination,Name+FPackageName::GetAssetPackageExtension());
            if(FPaths::FileExists(Filename))
            {
                UE_LOG(LogTemp,Error,TEXT("Refusing to replace %s. Use a new, empty kit directory."),*Filename);
                return false;
            }
            Package=CreatePackage(*PackageName);
            BP=FKismetEditorUtilities::CreateBlueprint(Parent,Package,FName(*Name),BPTYPE_Normal,FName(TEXT("ShiftKit")));
            if(!BP || !BP->SimpleConstructionScript) return false;
            USimpleConstructionScript* SCS=BP->SimpleConstructionScript;
            if(Parent==AActor::StaticClass())
            {
                Root=SCS->CreateNode(USceneComponent::StaticClass(),TEXT("SampleRoot"));
                SCS->AddNode(Root);
            }
            Graph=FBlueprintEditorUtils::FindEventGraph(BP);
            if(!Graph)
            {
                Graph=FBlueprintEditorUtils::CreateNewGraph(BP,FSchema::GN_EventGraph,UEdGraph::StaticClass(),FSchema::StaticClass());
                FBlueprintEditorUtils::AddUbergraphPage(BP,Graph);
            }
            // The object is brand new. Drop automatically inserted ghost events only.
            const auto Defaults=Graph->Nodes;
            for(auto& N:Defaults) Graph->RemoveNode(N);
            return true;
        }

        template<typename T> T* Part(FName Name,FVector Pos)
        {
            USCS_Node* N=BP->SimpleConstructionScript->CreateNode(T::StaticClass(),Name);
            if(Root) Root->AddChildNode(N);
            else
            {
                BP->SimpleConstructionScript->AddNode(N);
                N->SetParent(GetDefault<ACharacter>()->GetCapsuleComponent());
            }
            auto* C=CastChecked<T>(N->ComponentTemplate);
            C->SetMobility(EComponentMobility::Movable);
            C->SetRelativeLocation(Pos);
            return C;
        }

        UStaticMeshComponent* Marker(FName Name,FVector Pos,FVector Size)
        {
            auto* C=Part<UStaticMeshComponent>(Name,Pos);
            C->SetStaticMesh(LoadObject<UStaticMesh>(nullptr,TEXT("/Engine/BasicShapes/Cube.Cube")));
            C->SetCollisionProfileName(TEXT("NoCollision"));
            C->SetCollisionEnabled(ECollisionEnabled::NoCollision);
            C->SetGenerateOverlapEvents(false);
            C->SetCanEverAffectNavigation(false);
            C->SetRelativeScale3D(Size/100.);
            C->SetCastShadow(false);
            return C;
        }

        bool Compile()
        {
            FBlueprintEditorUtils::MarkBlueprintAsStructurallyModified(BP);
            FCompilerResultsLog Results;
            FKismetEditorUtilities::CompileBlueprint(BP,EBlueprintCompileOptions::None,&Results);
            UE_LOG(LogTemp,Display,TEXT("KIT_COMPILE %s errors=%d warnings=%d nodes=%d"),*BP->GetName(),
                Results.NumErrors,Results.NumWarnings,Graph->Nodes.Num());
            return BP->GeneratedClass && BP->Status!=BS_Error && Results.NumErrors==0 && Results.NumWarnings==0;
        }

        template<class T> T* Node(int X,int Y)
        {
            auto* N=NewObject<T>(Graph);
            N->CreateNewGuid();
            N->NodePosX=X; N->NodePosY=Y;
            Graph->AddNode(N,false,false);
            return N;
        }

        template<class T> T* Ready(T* N)
        {
            N->PostPlacedNewNode();
            N->AllocateDefaultPins();
            return N;
        }

        UK2Node_Event* Event(FName Name,int X,int Y)
        {
            auto* E=Node<UK2Node_Event>(X,Y);
            E->EventReference.SetExternalMember(Name,BP->ParentClass);
            E->bOverrideFunction=true;
            return Ready(E);
        }

        FCall* Call(UClass* Type,FName Name,int X,int Y,FPin* Target=nullptr)
        {
            auto* C=Node<FCall>(X,Y);
            UFunction* Fn=Type->FindFunctionByName(Name);
            if(!Fn) throw FGraphError{FString::Printf(TEXT("KIT_NO_FUNCTION %s.%s"),*Type->GetName(),*Name.ToString())};
            C->SetFromFunction(Fn);
            Ready(C);
            if(Target) Connect(Target,Pin(C,FSchema::PN_Self));
            return C;
        }

        FPin* Op(FName Name,FPin* A,FPin* B,int X,int Y)
        {
            auto* M=Call(UKismetMathLibrary::StaticClass(),Name,X,Y);
            Connect(A,Pin(M,TEXT("A")));
            if(B) Connect(B,Pin(M,TEXT("B")));
            else Literal(M,TEXT("B"),TEXT("0.0"));
            return Pin(M,FSchema::PN_ReturnValue);
        }

        FPin* Value(FName Name,int X,int Y)
        {
            auto* G=Node<UK2Node_VariableGet>(X,Y);
            G->VariableReference.SetSelfMember(Name);
            Ready(G);
            return Pin(G,Name);
        }

        UK2Node_ComponentBoundEvent* Listen(FName Name,int X,int Y)
        {
            auto* EventNode=Node<UK2Node_ComponentBoundEvent>(X,Y);
            auto* Component=FindFProperty<FObjectProperty>(BP->SkeletonGeneratedClass,TEXT("Driver"));
            auto* Delegate=FindFProperty<FMulticastDelegateProperty>(UOneLaneDriverComponent::StaticClass(),Name);
            if(!Component || !Delegate) throw FGraphError{TEXT("Driver event missing")};
            EventNode->InitializeComponentBoundEventParams(Component,Delegate);
            return Ready(EventNode);
        }

        FCall* Report(const TCHAR* Text,int X,int Y)
        {
            auto* P=Call(UKismetSystemLibrary::StaticClass(),TEXT("PrintString"),X,Y);
            Literal(P,TEXT("InString"),Text);
            Literal(P,TEXT("bPrintToScreen"),TEXT("false"));
            return P;
        }

        bool Member(FName Name,FName Kind,UObject* Object=nullptr,bool bExpose=false)
        {
            FEdGraphPinType T;
            T.PinCategory=Kind;
            T.PinSubCategoryObject=Object;
            if(Kind==FSchema::PC_Real) T.PinSubCategory=FSchema::PC_Double;
            if(!FBlueprintEditorUtils::AddMemberVariable(BP,Name,T)) return false;
            FBlueprintEditorUtils::SetBlueprintOnlyEditableFlag(BP,Name,!bExpose);
            return true;
        }

        FPin* Read(FName Name,UClass* Class,FPin* Target,int X,int Y)
        {
            auto* Get=Node<UK2Node_VariableGet>(X,Y);
            Get->VariableReference.SetExternalMember(Name,Class);
            Ready(Get);
            Connect(Target,Pin(Get,FSchema::PN_Self));
            return Pin(Get,Name);
        }

        UK2Node_VariableSet* Write(FName Name,int X,int Y,UClass* Class=nullptr,FPin* Target=nullptr)
        {
            auto* Set=Node<UK2Node_VariableSet>(X,Y);
            if(Class) Set->VariableReference.SetExternalMember(Name,Class);
            else Set->VariableReference.SetSelfMember(Name);
            Ready(Set);
            if(Target) Connect(Target,Pin(Set,FSchema::PN_Self));
            return Set;
        }

        UK2Node_InputKey* Key(FKey K,int X,int Y)
        {
            auto* Input=Node<UK2Node_InputKey>(X,Y);
            Input->InputKey=K;
            return Ready(Input);
        }

        UK2Node_IfThenElse* If(FPin* Condition,int X,int Y)
        {
            auto* Test=Ready(Node<UK2Node_IfThenElse>(X,Y));
            Connect(Condition,Pin(Test,TEXT("Condition")));
            return Test;
        }

        FPin* FromPost(FName Name,int X,int Y)
        {
            return Read(Name,GateClass,Value(TEXT("GateActor"),X-230,Y+70),X,Y);
        }

        bool Save(bool bUpdate=false)
        {
            if(!Compile())return false;
            if(bUpdate)
            {
                auto* CDO=BP->GeneratedClass->GetDefaultObject<AActor>();
                CDO->PrimaryActorTick.TickInterval=.05f;
                CDO->PrimaryActorTick.bStartWithTickEnabled=true;
            }
            if(BP->GeneratedClass->IsChildOf(ACharacter::StaticClass()))
            {
                auto* CDO=BP->GeneratedClass->GetDefaultObject<ACharacter>();
                CDO->GetCapsuleComponent()->SetCapsuleSize(34.f,70.f);
                CDO->AutoPossessAI=EAutoPossessAI::PlacedInWorldOrSpawned;
                CDO->AIControllerClass=AAIController::StaticClass();
                CDO->GetCharacterMovement()->MaxWalkSpeed=337.f;
                CDO->GetCharacterMovement()->bOrientRotationToMovement=true;
                CDO->bUseControllerRotationYaw=false;
            }
            if(BP->GeneratedClass->IsChildOf(AGameModeBase::StaticClass()))
            {
                auto* Mode=BP->GeneratedClass->GetDefaultObject<AGameModeBase>();
                Mode->HUDClass=HUDClass;
                Mode->DefaultPawnClass=nullptr;
            }
            BP->SetFlags(RF_Public | RF_Standalone);
            FAssetRegistryModule::AssetCreated(BP);
            Package->MarkPackageDirty();
            FSavePackageArgs Args;
            Args.TopLevelFlags=RF_Public|RF_Standalone;
            Args.SaveFlags=SAVE_NoError;
            return UPackage::SavePackage(Package,BP,*Filename,Args);
        }
    };


    static void Travel(FSample& S,FKey Key,const TCHAR* Map,int Y)
    {
        auto* Input=S.Key(Key,-1180,Y);
        auto* Load=S.Call(UGameplayStatics::StaticClass(),TEXT("OpenLevel"),-760,Y);
        if(Map)
        {
            Connect(Pin(Input,TEXT("Pressed")),Pin(Load,FSchema::PN_Execute));
            Literal(Load,TEXT("LevelName"),Map);
        }
        else
        {
            auto* Current=S.Call(UGameplayStatics::StaticClass(),TEXT("GetCurrentLevelName"),-1150,Y+175);
            Connect(Pin(Input,TEXT("Pressed")),Pin(Current,FSchema::PN_Execute));
            Exec(Current,Load);
            auto* AsName=S.Call(UKismetStringLibrary::StaticClass(),TEXT("Conv_StringToName"),-825,Y+245);
            Connect(Pin(Current,FSchema::PN_ReturnValue),Pin(AsName,TEXT("InString")));
            Connect(Pin(AsName,FSchema::PN_ReturnValue),Pin(Load,TEXT("LevelName")));
        }
    }

    static bool MakeGate()
    {
        FSample S;
        if(!S.Start(TEXT("BP_ShiftGate"))) return false;
        auto* Lane=S.Part<UOneLaneGateComponent>(TEXT("Gate"),FVector::ZeroVector);
        Lane->SlotsPerSide=3;
        auto* Yard=S.Part<UPortEchoRoomComponent>(TEXT("Yard"),FVector(0,150,110));
        Yard->RoomId=TEXT("Road");
        Yard->SetBoxExtent(FVector(1450,650,230));
        auto* Post=S.Part<UPortEchoRoomComponent>(TEXT("Office"),FVector(0,-750,110));
        Post->RoomId=TEXT("Post");
        Post->SetBoxExtent(FVector(320,250,230));
        auto* Hatch=S.Part<UPortEchoGateComponent>(TEXT("Vent"),FVector(0,-500,112));
        Hatch->GateId=TEXT("Hatch");
        Hatch->RoomA=TEXT("Road");
        Hatch->RoomB=TEXT("Post");
        Hatch->SetBoxExtent(FVector(9,85,110));
        Hatch->SetRelativeRotation(FRotator(0,-90,0));
        Hatch->bSealWhenClosed=true;
        S.Part<UPortEchoListenerComponent>(TEXT("Ear"),FVector(0,-652,126))->ThresholdDb=28.f;
        auto* Eye=S.Part<UShadeObserverComponent>(TEXT("Eye"),FVector(0,-460,130));
        Eye->SetRelativeRotation(FRotator(-8,90,0));
        Eye->RangeCm=1200.f;
        Eye->HalfAngle=25.f;
        Eye->CloseRevealCm=0.f;
        Eye->FullNoticeSeconds=.28f;
        auto* Lamp=S.Part<UPointLightComponent>(TEXT("SearchLamp"),FVector(0,0,335));
        Lamp->SetIntensityUnits(ELightUnits::Candelas);
        Lamp->SetIntensity(65.f);
        Lamp->SetLightColor(FLinearColor(1.f,.68f,.32f));
        Lamp->SetAttenuationRadius(755.f);
        Lamp->SetVisibility(false);
        // Real UE light and gameplay proxy share the same switch, transform and range.
        auto* SCS=S.BP->SimpleConstructionScript.Get();
        auto* Parent=SCS->FindSCSNode(TEXT("SearchLamp"));
        if(!Parent) return false;
        auto* Child=SCS->CreateNode(UShadeLightComponent::StaticClass(),TEXT("LightProxy"));
        Parent->AddChildNode(Child);
        auto* Proxy=CastChecked<UShadeLightComponent>(Child->ComponentTemplate);
        Proxy->Strength=2.f;
        Proxy->ReferenceIntensity=65.f;
        auto* Arm=S.Marker(TEXT("Barrier"),FVector(0,0,222),FVector(27,123,66));
        Arm->SetCollisionProfileName(TEXT("BlockAllDynamic"));
        Arm->SetCollisionEnabled(ECollisionEnabled::QueryAndPhysics);
        Arm->SetCanEverAffectNavigation(false);
        auto* Stop=S.Part<UPointLightComponent>(TEXT("StopLamp"),FVector(0,-40,115));
        Stop->SetIntensityUnits(ELightUnits::Candelas);
        Stop->SetIntensity(36.f);
        Stop->SetLightColor(FLinearColor(1.f,.025f,.003f));
        Stop->SetAttenuationRadius(365.f);
        Stop->SetVisibility(false);
        if(!S.Member(TEXT("Scenario"),FSchema::PC_String,nullptr,true) ||
           !S.Member(TEXT("Limited"),FSchema::PC_Boolean,nullptr,true) ||
           !S.Member(TEXT("Reserve"),FSchema::PC_Real,nullptr,true) ||
           !S.Member(TEXT("Heard"),FSchema::PC_Boolean) ||
           !S.Member(TEXT("Locked"),FSchema::PC_Boolean) ||
           !S.Member(TEXT("PowerCut"),FSchema::PC_Boolean) || !S.Compile()) return false;

        auto* Heard=S.Node<UK2Node_ComponentBoundEvent>(-1180,0);
        auto* Component=FindFProperty<FObjectProperty>(S.BP->SkeletonGeneratedClass,TEXT("Ear"));
        auto* Delegate=FindFProperty<FMulticastDelegateProperty>(UPortEchoListenerComponent::StaticClass(),TEXT("OnHeard"));
        if(!Component || !Delegate) return false;
        Heard->InitializeComponentBoundEventParams(Component,Delegate);
        S.Ready(Heard);
        auto* Listen=S.Write(TEXT("Heard"),-690,0);
        Literal(Listen,TEXT("Heard"),TEXT("true"));
        Exec(Heard,Listen);
        auto* Light=S.Call(USceneComponent::StaticClass(),TEXT("SetVisibility"),-265,0,S.Value(TEXT("SearchLamp"),-550,205));
        Literal(Light,TEXT("bNewVisibility"),TEXT("true"));
        Exec(Listen,Light);
        Exec(Light,S.Report(TEXT("NS heard"),245,0));

        // An admission stop is not a physical barrier. Query the live sensor immediately before dropping it.
        auto* Tick=S.Event(TEXT("ReceiveTick"),-2060,565);
        auto* Parallel=S.Ready(S.Node<UK2Node_ExecutionSequence>(-1620,565));
        Exec(Tick,Parallel);
        // Optional fourth scenario. Consume only actual held time, including fractional frames.
        auto* UsesBattery=S.Op(TEXT("BooleanAND"),S.Value(TEXT("PowerCut"),-1895,-1025),S.Value(TEXT("Limited"),-1895,-895),-1500,-1025);
        auto* Drain=S.If(UsesBattery,-1080,-975);
        Connect(Parallel->GetThenPinGivenIndex(0),Pin(Drain,FSchema::PN_Execute));
        auto* Left=S.Op(TEXT("Subtract_DoubleDouble"),S.Value(TEXT("Reserve"),-1250,-520),Pin(Tick,TEXT("DeltaSeconds")),-910,-615);
        auto* Clamped=S.Op(TEXT("FMax"),Left,nullptr,-520,-610);
        auto* Spend=S.Write(TEXT("Reserve"),-115,-975);
        Connect(Clamped,Pin(Spend,TEXT("Reserve")));
        Exec(Drain,Spend);
        auto* Test=S.Op(TEXT("LessEqual_DoubleDouble"),S.Value(TEXT("Reserve"),-95,-595),nullptr,240,-660);
        auto* Empty=S.If(Test,680,-975);
        Exec(Spend,Empty);
        auto* Restore=S.Write(TEXT("PowerCut"),1120,-975);
        Literal(Restore,TEXT("PowerCut"),TEXT("false"));
        Exec(Empty,Restore);
        auto* RestoreLamp=S.Call(ULightComponent::StaticClass(),TEXT("SetIntensity"),1560,-975,S.Value(TEXT("SearchLamp"),1280,-765));
        Literal(RestoreLamp,TEXT("NewIntensity"),TEXT("65.0"));
        Exec(Restore,RestoreLamp);
        Exec(RestoreLamp,S.Report(TEXT("NS empty"),2080,-975));
        auto* IsLocked=S.If(S.Value(TEXT("Locked"),-1170,810),-770,565);
        Connect(Parallel->GetThenPinGivenIndex(1),Pin(IsLocked,FSchema::PN_Execute));
        auto* Check=S.Call(UOneLaneGateComponent::StaticClass(),TEXT("CanCloseNow"),-325,635,S.Value(TEXT("Gate"),-545,870));
        Connect(Pin(IsLocked,FSchema::PN_Else),Pin(Check,FSchema::PN_Execute));
        auto* Safe=S.If(Pin(Check,FSchema::PN_ReturnValue),90,635);
        Exec(Check,Safe);
        auto Position=[&](int X,int Y)
        {
            return S.Read(TEXT("RelativeLocation"),USceneComponent::StaticClass(),S.Value(TEXT("Barrier"),X-235,Y+60),X,Y);
        };
        auto At=[&](const TCHAR* Vector,int X,int Y)
        {
            auto* Near=S.Call(UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_VectorVector"),X,Y);
            Connect(Position(X-325,Y+60),Pin(Near,TEXT("A")));
            Literal(Near,TEXT("B"),Vector);
            return Pin(Near,FSchema::PN_ReturnValue);
        };
        auto Move=[&](int X,int Y)
        {
            return S.Call(USceneComponent::StaticClass(),TEXT("K2_SetRelativeLocation"),X,Y,S.Value(TEXT("Barrier"),X-238,Y+237));
        };
        // Use the live sensor on every step, not a one-time delay before lowering.
        auto* Next=S.Call(UKismetMathLibrary::StaticClass(),TEXT("VInterpTo_Constant"),725,150);
        Connect(Position(305,220),Pin(Next,TEXT("Current")));
        Literal(Next,TEXT("Target"),TEXT("0,0,48"));
        Literal(Next,TEXT("InterpSpeed"),TEXT("348.0"));
        Connect(Pin(Tick,TEXT("DeltaSeconds")),Pin(Next,TEXT("DeltaTime")));
        auto* Lower=Move(1275,635);
        Connect(Pin(Next,FSchema::PN_ReturnValue),Pin(Lower,TEXT("NewLocation")));
        Exec(Safe,Lower);
        auto* Bottom=S.If(At(TEXT("0,0,48"),1700,210),2085,635);
        Exec(Lower,Bottom);
        auto* Closed=S.Write(TEXT("Locked"),2450,635);
        Literal(Closed,TEXT("Locked"),TEXT("true"));
        Exec(Bottom,Closed);
        auto* Red=S.Call(USceneComponent::StaticClass(),TEXT("SetVisibility"),2860,635,S.Value(TEXT("StopLamp"),2640,895));
        Literal(Red,TEXT("bNewVisibility"),TEXT("true"));
        Exec(Closed,Red);
        Exec(Red,S.Report(TEXT("NS locked"),3390,635));

        auto* AtTop=S.If(At(TEXT("0,0,222"),195,1530),625,1285);
        Connect(Pin(Safe,FSchema::PN_Else),Pin(AtTop,FSchema::PN_Execute));
        auto* Abort=Move(1280,1285);
        Literal(Abort,TEXT("NewLocation"),TEXT("0,0,222"));
        Connect(Pin(AtTop,FSchema::PN_Else),Pin(Abort,FSchema::PN_Execute));
        Exec(Abort,S.Report(TEXT("NS retracted"),1890,1285));

        auto* Reset=S.Key(EKeys::SpaceBar,-1180,2050);
        auto* Ready=S.If(S.Value(TEXT("Locked"),-650,2260),-250,2050);
        auto* Restricted=S.If(S.Value(TEXT("Limited"),-1170,2280),-840,2050);
        Connect(Pin(Reset,TEXT("Pressed")),Pin(Restricted,FSchema::PN_Execute));
        Connect(Pin(Restricted,FSchema::PN_Else),Pin(Ready,FSchema::PN_Execute));
        auto* Up=Move(260,2050);
        Literal(Up,TEXT("NewLocation"),TEXT("0,0,222"));
        Exec(Ready,Up);
        auto* Put=S.Write(TEXT("Locked"),860,2050);
        Literal(Put,TEXT("Locked"),TEXT("false"));
        Exec(Up,Put);
        auto* Dark=S.Call(USceneComponent::StaticClass(),TEXT("SetVisibility"),1305,2050,S.Value(TEXT("StopLamp"),1030,2275));
        Literal(Dark,TEXT("bNewVisibility"),TEXT("false"));
        Exec(Put,Dark);
        auto* Open=S.Write(TEXT("bOpen"),1830,2050,UOneLaneGateComponent::StaticClass(),S.Value(TEXT("Gate"),1575,2275));
        Literal(Open,TEXT("bOpen"),TEXT("true"));
        Exec(Dark,Open);
        Exec(Open,S.Report(TEXT("NS resumed"),2290,2050));

        auto* Cut=S.Key(EKeys::E,-2260,2910);
        auto* Unlimited=S.Call(UKismetMathLibrary::StaticClass(),TEXT("Not_PreBool"),-2260,2490);
        Connect(S.Value(TEXT("Limited"),-2500,2460),Pin(Unlimited,TEXT("A")));
        auto* LeftForCut=S.Op(TEXT("Greater_DoubleDouble"),S.Value(TEXT("Reserve"),-2590,2735),nullptr,-2260,2695);
        auto* CanCut=S.Op(TEXT("BooleanOR"),Pin(Unlimited,FSchema::PN_ReturnValue),LeftForCut,-1835,2500);
        auto* Allowed=S.If(CanCut,-1330,2790);
        Connect(Pin(Cut,TEXT("Pressed")),Pin(Allowed,FSchema::PN_Execute));
        for(int I:{0,1})
        {
            const int Y=2790+480*I;
            auto* Power=S.Write(TEXT("PowerCut"),-670,Y);
            Literal(Power,TEXT("PowerCut"),I?TEXT("false"):TEXT("true"));
            if(I) Connect(Pin(Cut,TEXT("Released")),Pin(Power,FSchema::PN_Execute));
            else Exec(Allowed,Power);
            auto* Set=S.Call(ULightComponent::StaticClass(),TEXT("SetIntensity"),-270,Y,S.Value(TEXT("SearchLamp"),-515,Y+196));
            Literal(Set,TEXT("NewIntensity"),I?TEXT("65.0"):TEXT("0.0"));
            Exec(Power,Set);
            Exec(Set,S.Report(I?TEXT("NS power_on"):TEXT("NS power_off"),250,Y));
        }
        Travel(S,EKeys::One,TEXT("/Game/NightShift/NS_Exposed"),3805);
        Travel(S,EKeys::Two,TEXT("/Game/NightShift/NS_Sealed"),4225);
        Travel(S,EKeys::Three,TEXT("/Game/NightShift/NS_Cover"),4645);
        Travel(S,EKeys::Four,TEXT("/Game/NightShift/NS_Trial"),5065);
        Travel(S,EKeys::R,nullptr,5500);
        auto* Quit=S.Call(UKismetSystemLibrary::StaticClass(),TEXT("QuitGame"),-700,6180);
        Connect(Pin(S.Key(EKeys::Escape,-1180,6180),TEXT("Pressed")),Pin(Quit,FSchema::PN_Execute));
        if(!S.Save(true)) return false;
        GateClass=S.BP->GeneratedClass;
        return true;
    }

    static bool MakePod()
    {
        FSample S;
        if(!S.Start(TEXT("BP_Courier"),ACharacter::StaticClass())) return false;
        auto* SCS=S.BP->SimpleConstructionScript.Get();
        SCS->AddNode(SCS->CreateNode(UOneLaneDriverComponent::StaticClass(),TEXT("Driver")));
        S.Marker(TEXT("Hull"),FVector(0,0,-28),FVector(59,55,69));
        S.Marker(TEXT("Stripe"),FVector(14,0,9),FVector(11,52,7));
        S.Marker(TEXT("Cab"),FVector(-11,0,13),FVector(22,38,16));
        S.Marker(TEXT("Skirt"),FVector(0,0,-57),FVector(63,61,18));
        S.Marker(TEXT("LampA"),FVector(30,-16,-29),FVector(5,11,10));
        S.Marker(TEXT("LampB"),FVector(30,16,-29),FVector(5,11,10));
        auto* Body=S.Part<UShadeTargetComponent>(TEXT("Body"),FVector(0,0,-68));
        Body->HeightScale=.52f;
        Body->Ambient=.025f;
        if(!S.Member(TEXT("GateActor"),FSchema::PC_Object,GateClass,true) ||
           !S.Member(TEXT("JoinDelay"),FSchema::PC_Real,nullptr,true) ||
           !S.Member(TEXT("WatchMemory"),FSchema::PC_Struct,FShadeMemory::StaticStruct()) || !S.Compile())return false;
        auto* Start=S.Event(TEXT("ReceiveBeginPlay"),-920,0);
        auto* Delay=S.Call(UKismetSystemLibrary::StaticClass(),TEXT("Delay"),-460,0);
        Connect(S.Value(TEXT("JoinDelay"),-820,220),Pin(Delay,TEXT("Duration")));
        Exec(Start,Delay);
        auto* Drive=S.Call(UOneLaneDriverComponent::StaticClass(),TEXT("BeginPassageAt"),80,0,S.Value(TEXT("Driver"),-220,240));
        Connect(S.Value(TEXT("GateActor"),-220,340),Pin(Drive,TEXT("GateActor")));
        Exec(Delay,Drive);
        auto* Branch=S.Ready(S.Node<UK2Node_IfThenElse>(610,0));
        Exec(Drive,Branch);
        Connect(Pin(Drive,FSchema::PN_ReturnValue),Pin(Branch,TEXT("Condition")));
        Exec(Branch,S.Report(TEXT("NS queued"),1020,-60));
        Connect(Pin(Branch,FSchema::PN_Else),Pin(S.Report(TEXT("NS refused"),1020,280),FSchema::PN_Execute));

        auto* Admitted=S.Listen(TEXT("OnAdmitted"),-920,640);
        auto* Pass=S.Report(TEXT("NS admitted"),-320,640);
        Exec(Admitted,Pass);
        auto* World=S.Node<UK2Node_GetSubsystem>(125,850);
        World->Initialize(UPortEchoSubsystem::StaticClass());
        S.Ready(World);
        auto* Emit=S.Call(UPortEchoSubsystem::StaticClass(),TEXT("EmitNoise"),570,640,World->GetResultPin());
        Exec(Pass,Emit);
        auto* Origin=S.Call(AActor::StaticClass(),TEXT("K2_GetActorLocation"),155,1015);
        Connect(Pin(Origin,FSchema::PN_ReturnValue),Pin(Emit,TEXT("Source")));
        Literal(Emit,TEXT("SourceDb"),TEXT("56.0"));
        Literal(Emit,TEXT("Kind"),TEXT("DriveRelay"));
        auto* Stalled=S.Listen(TEXT("OnStalled"),-920,1080);
        Exec(Stalled,S.Report(TEXT("NS stalled"),-320,1080));
        auto* Done=S.Listen(TEXT("OnFinished"),-920,1580);
        auto* Outcome=S.Node<UK2Node_SwitchEnum>(-300,1580);
        Outcome->SetEnum(StaticEnum<EOneLaneEnd>());
        S.Ready(Outcome);
        Exec(Done,Outcome);
        Connect(Pin(Done,TEXT("Result")),Pin(Outcome,TEXT("Selection")));
        auto* Success=S.Report(TEXT("NS delivered"),230,1560);
        Connect(Pin(Outcome,TEXT("Completed")),Pin(Success,FSchema::PN_Execute));
        // This is where a game's behavior tree or next objective would resume.
        Exec(Success,S.Call(AActor::StaticClass(),TEXT("K2_DestroyActor"),810,1560));
        auto* Error=S.Report(TEXT("NS interrupted"),230,1960);
        for(const TCHAR* Value:{TEXT("Cancelled"),TEXT("Expired"),TEXT("GateLost"),TEXT("ControllerLost"),TEXT("MoveReplaced")})
            Connect(Pin(Outcome,Value),Pin(Error,FSchema::PN_Execute));

        // Each courier owns its memory for this observer. Never mix two targets into one integrator.
        auto* Tick=S.Event(TEXT("ReceiveTick"),-920,2640);
        auto* Following=S.Read(TEXT("bFollowing"),UOneLaneDriverComponent::StaticClass(),S.Value(TEXT("Driver"),-980,3010),-705,2930);
        auto* Active=S.If(Following,-405,2640);
        Exec(Tick,Active);
        auto* Scan=S.Call(UShadeObserverComponent::StaticClass(),TEXT("Scan"),160,2640,S.FromPost(TEXT("Eye"),-110,2895));
        Connect(S.Value(TEXT("Body"),-120,3115),Pin(Scan,TEXT("Target")));
        Exec(Active,Scan);
        auto* Advance=S.Call(UShadeObserverComponent::StaticClass(),TEXT("Advance"),880,2640,S.FromPost(TEXT("Eye"),595,2460));
        Connect(Pin(Scan,FSchema::PN_ReturnValue),Pin(Advance,TEXT("Reading")));
        Connect(Pin(Tick,TEXT("DeltaSeconds")),Pin(Advance,TEXT("DeltaSeconds")));
        Connect(S.Value(TEXT("WatchMemory"),485,3020),Pin(Advance,TEXT("Memory")));
        Exec(Scan,Advance);
        auto* After=S.Value(TEXT("WatchMemory"),1015,3080);
        GetDefault<FSchema>()->SplitPin(After,false);
        auto* Seen=S.If(Pin(After->GetOwningNode(),TEXT("WatchMemory_bJustDetected")),1445,2640);
        Exec(Advance,Seen);
        auto* Close=S.Write(TEXT("bOpen"),1920,2640,UOneLaneGateComponent::StaticClass(),S.FromPost(TEXT("Gate"),1620,3805));
        Literal(Close,TEXT("bOpen"),TEXT("false"));
        Exec(Seen,Close);
        Exec(Close,S.Report(TEXT("NS detected"),2440,2640));
        return S.Save(true);
    }

    static bool MakeHUD()
    {
        FSample S;
        if(!S.Start(TEXT("BP_ShiftHUD"),AHUD::StaticClass()) ||
           !S.Member(TEXT("GateActor"),FSchema::PC_Object,GateClass) || !S.Compile()) return false;
        auto* Start=S.Event(TEXT("ReceiveBeginPlay"),-1300,-1090);
        auto* Get=S.Call(UGameplayStatics::StaticClass(),TEXT("GetActorOfClass"),-800,-1090);
        GetDefault<FSchema>()->TrySetDefaultObject(*Pin(Get,TEXT("ActorClass")),GateClass);
        auto* Remember=S.Write(TEXT("GateActor"),-190,-1090);
        if(Get->FindPin(FSchema::PN_Execute))
        {
            Exec(Start,Get);
            Exec(Get,Remember);
        }
        else Exec(Start,Remember);
        Connect(Pin(Get,FSchema::PN_ReturnValue),Pin(Remember,TEXT("GateActor")));

        auto* Draw=S.Event(TEXT("ReceiveDrawHUD"),-1300,0);
        auto* Valid=S.Call(UKismetSystemLibrary::StaticClass(),TEXT("IsValid"),-965,440);
        Connect(S.Value(TEXT("GateActor"),-1280,570),Pin(Valid,TEXT("Object")));
        auto* HasGate=S.If(Pin(Valid,FSchema::PN_ReturnValue),-525,0);
        Exec(Draw,HasGate);
        UEdGraphNode* Last=HasGate;
        // Use viewport-relative numbers so the same graph also works in a small PIE window.
        auto Relative=[&](const TCHAR* Size,double Fraction,int X,int Y)
        {
            auto* Value=S.Call(UKismetMathLibrary::StaticClass(),TEXT("Multiply_IntFloat"),X,Y);
            Connect(Pin(Draw,Size),Pin(Value,TEXT("A")));
            Literal(Value,TEXT("B"),FString::Printf(TEXT("%.7f"),Fraction));
            return Pin(Value,FSchema::PN_ReturnValue);
        };
        auto Panel=[&](int X,double Y,double H,const TCHAR* Color)
        {
            auto* P=S.Call(AHUD::StaticClass(),TEXT("DrawRect"),X,0);
            Exec(Last,P);
            Last=P;
            Literal(P,TEXT("RectColor"),Color);
            Connect(Pin(Draw,TEXT("SizeX")),Pin(P,TEXT("ScreenW")));
            if(Y!=0) Connect(Relative(TEXT("SizeY"),Y,X-250,410),Pin(P,TEXT("ScreenY")));
            Connect(Relative(TEXT("SizeY"),H,X-250,590),Pin(P,TEXT("ScreenH")));
        };
        Panel(0,0,.113,TEXT("(R=0.003,G=0.011,B=0.022,A=0.965)"));
        Panel(605,.113,.003,TEXT("(R=0.06,G=0.75,B=0.65,A=0.88)"));
        Panel(1210,.926,.074,TEXT("(R=0.003,G=0.011,B=0.022,A=0.965)"));
        auto Label=[&](int X,FPin* Dynamic,const TCHAR* Caption,double U,double V,double Scale,const TCHAR* Color)
        {
            auto* T=S.Call(AHUD::StaticClass(),TEXT("DrawText"),X,0);
            Exec(Last,T);
            Last=T;
            if(Dynamic) Connect(Dynamic,Pin(T,TEXT("Text")));
            else Literal(T,TEXT("Text"),Caption);
            Literal(T,TEXT("TextColor"),Color);
            Connect(Relative(TEXT("SizeX"),U,X-275,470),Pin(T,TEXT("ScreenX")));
            Connect(Relative(TEXT("SizeY"),V,X-275,660),Pin(T,TEXT("ScreenY")));
            Connect(Relative(TEXT("SizeX"),Scale/1440.,X-275,850),Pin(T,TEXT("Scale")));
        };
        auto State=[&](FPin* Test,const TCHAR* A,const TCHAR* B,int X,int Y,FPin* BPin=nullptr)
        {
            auto* Which=S.Call(UKismetMathLibrary::StaticClass(),TEXT("SelectString"),X,Y);
            Connect(Test,Pin(Which,TEXT("bPickA")));
            Literal(Which,TEXT("A"),A);
            if(BPin) Connect(BPin,Pin(Which,TEXT("B")));
            else Literal(Which,TEXT("B"),B);
            return Pin(Which,FSchema::PN_ReturnValue);
        };
        const auto* White=TEXT("(R=0.88,G=0.95,B=1.0,A=1.0)");
        const auto* Mint=TEXT("(R=0.18,G=0.92,B=0.78,A=1.0)");
        const auto* Fiery=TEXT("(R=1.0,G=0.56,B=0.18,A=1.0)");
        const auto* Slate=TEXT("(R=0.47,G=0.67,B=0.78,A=1.0)");
        Label(1970,nullptr,TEXT("NIGHT SHIFT"),.023,.013,1.76,Mint);
        Label(2600,S.FromPost(TEXT("Scenario"),2310,-345),nullptr,.023,.061,1.16,White);
        Label(3260,nullptr,TEXT("01   SOUND"),.277,.018,1.09,Slate);
        auto* Heard=State(S.FromPost(TEXT("Heard"),3120,-410),TEXT("HEARD"),TEXT("QUIET"),3570,-390);
        Label(3950,Heard,nullptr,.277,.052,1.61,White);
        Label(4620,nullptr,TEXT("02   LAMP"),.432,.018,1.09,Slate);
        auto* Online=State(S.FromPost(TEXT("Heard"),4200,-665),TEXT("LIT"),TEXT("IDLE"),4590,-650);
        auto* Switch=State(S.FromPost(TEXT("PowerCut"),4590,-315),TEXT("CUT"),TEXT(""),4980,-390,Online);
        Label(5460,Switch,nullptr,.432,.052,1.61,Fiery);

        Label(6120,nullptr,TEXT("03   ACCESS"),.577,.018,1.09,Slate);
        auto* Status=S.Call(UOneLaneGateComponent::StaticClass(),TEXT("GetStatus"),5960,-700,S.FromPost(TEXT("Gate"),5580,-700));
        GetDefault<FSchema>()->SplitPin(Pin(Status,FSchema::PN_ReturnValue),false);
        auto* All=S.Call(UKismetMathLibrary::StaticClass(),TEXT("EqualEqual_IntInt"),6630,-1570);
        Connect(Pin(Status,TEXT("ReturnValue_Completed")),Pin(All,TEXT("A")));
        Literal(All,TEXT("B"),TEXT("6"));
        auto* Done=State(Pin(All,FSchema::PN_ReturnValue),TEXT("CLEAR"),TEXT("OPEN"),6920,-1520);
        auto* LastState=State(S.FromPost(TEXT("Limited"),5660,-1490),TEXT("ALARM"),TEXT("LOCKED"),6180,-1400);
        auto* Closing=S.Call(UKismetMathLibrary::StaticClass(),TEXT("SelectString"),6620,-1050);
        Connect(S.FromPost(TEXT("Locked"),6230,-1000),Pin(Closing,TEXT("bPickA")));
        Connect(LastState,Pin(Closing,TEXT("A")));
        Literal(Closing,TEXT("B"),TEXT("CLEARING"));
        auto* Display=S.Call(UKismetMathLibrary::StaticClass(),TEXT("SelectString"),6920,-440);
        Connect(Pin(Status,TEXT("ReturnValue_bOpen")),Pin(Display,TEXT("bPickA")));
        Connect(Done,Pin(Display,TEXT("A")));
        Connect(Pin(Closing,FSchema::PN_ReturnValue),Pin(Display,TEXT("B")));
        auto* Signal=Pin(Display,FSchema::PN_ReturnValue);
        Label(7410,Signal,nullptr,.577,.052,1.61,Fiery);
        auto Number=[&](const TCHAR* Key,const TCHAR* Tail,int X)
        {
            auto* N=S.Call(UKismetStringLibrary::StaticClass(),TEXT("BuildString_Int"),X,-365);
            Connect(Pin(Status,Key),Pin(N,TEXT("InInt")));
            Literal(N,TEXT("Suffix"),Tail);
            return Pin(N,FSchema::PN_ReturnValue);
        };
        Label(8070,nullptr,TEXT("ON ROUTE"),.766,.018,1.09,Slate);
        Label(8920,Number(TEXT("ReturnValue_InFlight"),TEXT(""),8420),nullptr,.766,.052,1.61,White);
        Label(9580,nullptr,TEXT("ARRIVED"),.881,.018,1.09,Slate);
        Label(10430,Number(TEXT("ReturnValue_Completed"),TEXT(" / 6"),9930),nullptr,.881,.052,1.61,Mint);
        Label(11090,nullptr,TEXT("[1] Open     [2] Sealed     [3] Screen     [4] Trial"),.023,.945,1.21,White);
        auto* Controls=State(S.FromPost(TEXT("Limited"),10990,-360),
            TEXT("Hold [E]  Cut power    /    8 s total    /    Avoid alarm"),
            TEXT("Hold [E]  Cut power        [SPACE]  Reopen"),11415,-420);
        Label(12090,Controls,nullptr,.395,.945,1.21,Mint);
        Label(12750,nullptr,TEXT("[R]  Retry       [ESC]  Exit"),.792,.945,1.21,White);
        auto* Trial=S.If(S.FromPost(TEXT("Limited"),13175,-290),13545,0);
        Exec(Last,Trial);
        Last=Trial;
        Panel(14200,.116,.011,TEXT("(R=0.04,G=0.015,B=0.009,A=1.0)"));
        auto* Normalized=S.Call(UKismetMathLibrary::StaticClass(),TEXT("Divide_DoubleDouble"),14410,-620);
        Connect(S.FromPost(TEXT("Reserve"),14070,-640),Pin(Normalized,TEXT("A")));
        Literal(Normalized,TEXT("B"),TEXT("8.0"));
        auto* Width=S.Op(TEXT("Multiply_IntFloat"),Pin(Draw,TEXT("SizeX")),Pin(Normalized,FSchema::PN_ReturnValue),14860,-500);
        auto* Bar=S.Call(AHUD::StaticClass(),TEXT("DrawRect"),15410,0);
        Exec(Last,Bar);
        Literal(Bar,TEXT("RectColor"),TEXT("(R=1,G=0.42,B=0.065,A=1)"));
        Connect(Width,Pin(Bar,TEXT("ScreenW")));
        Connect(Relative(TEXT("SizeY"),.116,15110,405),Pin(Bar,TEXT("ScreenY")));
        Connect(Relative(TEXT("SizeY"),.011,15110,615),Pin(Bar,TEXT("ScreenH")));
        if(!S.Save())return false;
        HUDClass=S.BP->GeneratedClass;
        FSample Mode;
        return Mode.Start(TEXT("BP_ShiftMode"),AGameModeBase::StaticClass()) && Mode.Save();
    }
}

UShiftSamplesCommandlet::UShiftSamplesCommandlet()
{
    IsClient=false;
    IsServer=false;
    IsEditor=true;
    LogToConsole=true;
    ShowErrorCount=true;
}

int32 UShiftSamplesCommandlet::Main(const FString& Params)
{
    if(!FParse::Value(*Params,TEXT("ShiftFolder="),ShiftKit::Destination) ||
       FPaths::IsRelative(ShiftKit::Destination) || !FPaths::DirectoryExists(ShiftKit::Destination))
    {
        UE_LOG(LogTemp,Error,TEXT("Use -ShiftFolder=<absolute path to a new NightShift directory>"));
        return 1;
    }
    try
    {
        if(!ShiftKit::MakeGate() || !ShiftKit::MakePod() || !ShiftKit::MakeHUD())return 1;
    }
    catch(const ShiftKit::FGraphError& Error)
    {
        UE_LOG(LogTemp,Error,TEXT("%s"),*Error.Message);
        return 1;
    }
    UE_LOG(LogTemp,Display,TEXT("KIT_ASSETS_OK"));
    return 0;
}
