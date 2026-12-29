#include "OneLaneGate.h"
#include "OneLaneDriver.h"
#include "OneLanePolicy.h"
#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"
#include "UObject/UnrealType.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOneLanePolicyTest,"DunePass.OneLane.BatchFairness",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOneLanePolicyTest::RunTest(const FString& Parameters)
{
    using Way = EOneLaneDirection;
    using OneLane::Pick;
    TestEqual(TEXT("Earlier ready front enters first"), Pick(Way::None,0,0,2,8,3),3);
    TestEqual(TEXT("A lone ready reverse head can enter"), Pick(Way::None,0,0,2,-1,6),6);
    TestEqual(TEXT("No ready actors"), Pick(Way::Forward,0,16,2,-1,-1),INDEX_NONE);
    int32 Samples=0;
    for(const Way Last : {Way::Forward,Way::Reverse})
    for(int32 Limit=1;Limit<=16;++Limit)
    for(int32 Served=0;Served<=20;++Served)
    for(int32 Transit=0;Transit<=3;++Transit)
    for(int32 Mask=0;Mask<4;++Mask)
    {
        const int32 Fwd=(Mask&1)?1:INDEX_NONE;
        const int32 Rev=(Mask&2)?2:INDEX_NONE;
        const bool Forward=Last==Way::Forward;
        const int32 Same=Forward?Fwd:Rev, Other=Forward?Rev:Fwd;
        const int32 Active=Pick(Last,Transit,Served,Limit,Fwd,Rev);
        ++Samples;
        if(Active!=INDEX_NONE)
        {
            if(Active!=Same && Active!=Other) return false;
            if(Transit && Active!=Same) return false;
            if(Other!=INDEX_NONE && Served>=Limit && Active==Same) return false;
            if(Same!=INDEX_NONE && Served<Limit && Active!=Same) return false;
        }
        else if((!Transit && Mask) || (Transit && Same!=INDEX_NONE && (Other==INDEX_NONE || Served<Limit)))
            return false;
    }
    TestEqual(TEXT("Dispatch combinations"),Samples,10752);
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOneLaneShapeTest,"DunePass.OneLane.Layout",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOneLaneShapeTest::RunTest(const FString& Parameters)
{
    auto* G=NewObject<UOneLaneGateComponent>();
    TestTrue(TEXT("Valid defaults"),G->IsLayoutValid());
    using D=EOneLaneDirection;
    TestEqual(TEXT("Forward position"),G->GetSlot(D::Forward),FVector(-515,150,0));
    TestEqual(TEXT("Reverse position"),G->GetSlot(D::Reverse),FVector(515,-150,0));
    TestEqual(TEXT("Negative index"),G->GetSlot(D::Forward,-4),G->GetSlot(D::Forward));
    TestEqual(TEXT("Maximum index"),G->GetSlot(D::Reverse,200),G->GetSlot(D::Reverse,5));
    G->AgentRadius=95;
    TestFalse(TEXT("Oversized agents"),G->IsLayoutValid());
    G->AgentRadius=34;
    G->ReachRadius=70;
    TestFalse(TEXT("Waypoint ambiguity"),G->IsLayoutValid());
    TestFalse(TEXT("Without a world we cannot close"),G->CanCloseNow());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FOneLaneBlueprintTest,"DunePass.OneLane.BlueprintContract",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FOneLaneBlueprintTest::RunTest(const FString& Parameters)
{
    const auto* Gate=UOneLaneGateComponent::StaticClass();
    const auto* Driver=UOneLaneDriverComponent::StaticClass();
#if WITH_EDITOR
    TestTrue(TEXT("Place a gate"),Gate->HasMetaData(TEXT("BlueprintSpawnableComponent")));
    TestTrue(TEXT("Add a driver"),Driver->HasMetaData(TEXT("BlueprintSpawnableComponent")));
#endif
    for(const FName Name:{FName("Join"),FName("Withdraw"),FName("GetGuide"),FName("GetStatus"),FName("CanCloseNow"),
                           FName("GetSlot"),FName("ReleaseIfClear"),FName("DrawLane")})
    {
        const UFunction* Fn=Gate->FindFunctionByName(Name);
        TestTrue(*Name.ToString(),Fn && Fn->HasAnyFunctionFlags(FUNC_BlueprintCallable));
        if(Name=="CanCloseNow") TestTrue(TEXT("The overlap query needs execution pins"),Fn&&!Fn->HasAnyFunctionFlags(FUNC_BlueprintPure));
    }
    for(const FName Name:{FName("BeginPassage"),FName("BeginPassageAt"),FName("CancelPassage")})
    {
        const UFunction* Fn=Driver->FindFunctionByName(Name);
        TestTrue(*Name.ToString(),Fn && Fn->HasAnyFunctionFlags(FUNC_BlueprintCallable));
    }
    for(const FName Name:{FName("OnAdmitted"),FName("OnFinished"),FName("OnStalled")})
    {
        const FProperty* Event=Driver->FindPropertyByName(Name);
        TestTrue(*Name.ToString(),Event && Event->HasAnyPropertyFlags(CPF_BlueprintAssignable));
    }
    return true;
}
#endif
