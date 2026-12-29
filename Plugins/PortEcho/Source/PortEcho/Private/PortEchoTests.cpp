#include "PortEchoSubsystem.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPortEchoClueTest,"HushDock.PortEcho.Investigation",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPortEchoClueTest::RunTest(const FString& Parameters)
{
    FPortEchoPath Path;
    FPortEchoClue Clue;
    TestFalse(TEXT("A missing path is always silent"),UPortEchoSubsystem::MakeClue(Path,70,0,"Tap",Clue));
    Path.Status=EPortEchoStatus::Found;
    Path.ArrivalGate="Arch";
    Path.LossDb=18;
    Path.ApparentOrigin=FVector(120,40,160);
    Path.Points={ FVector(420,40,160),Path.ApparentOrigin,FVector(0,-700,10) };
    TestTrue(TEXT("Equality meets the threshold"),UPortEchoSubsystem::MakeClue(Path,53,35,"Tap",Clue));
    TestEqual(TEXT("On this side of the opening"),Clue.Investigate,FVector(205,40,160));
    TestEqual(TEXT("Clue names the local opening"),Clue.ArrivalGate,FName("Arch"));
    TestFalse(TEXT("Indirect"),Clue.bSameRoom);
    TestFalse(TEXT("Below threshold"),UPortEchoSubsystem::MakeClue(Path,52.9f,35,"Tap",Clue));
    TestTrue(TEXT("Failed queries clear stale coordinates"),Clue.Investigate.IsZero());
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPortEchoExposureTest,"HushDock.PortEcho.BlueprintContract",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FPortEchoExposureTest::RunTest(const FString& Parameters)
{
    const UClass* API=UPortEchoSubsystem::StaticClass();
#if WITH_EDITOR
    TestTrue(TEXT("Subsystem visible to blueprint lookup"),API->HasMetaData(TEXT("BlueprintType")));
    TestTrue(TEXT("Gate component spawnable"),UPortEchoGateComponent::StaticClass()->HasMetaData(TEXT("BlueprintSpawnableComponent")));
#endif
    for(const FName N : {FName("TraceSound"), FName("TraceMany"), FName("EmitNoise"), FName("MakeClue"), FName("ApplyPath"), FName("PlayPath"), FName("DrawSoundPath"), FName("ValidateLayout")})
    {
        UFunction* Func=API->FindFunctionByName(N);
        TestTrue(*N.ToString(),Func && Func->HasAnyFunctionFlags(FUNC_BlueprintCallable));
        if (N != FName("MakeClue"))
        {
            TestTrue(*FString::Printf(TEXT("%s exposes execution pins"),*N.ToString()),Func && !Func->HasAnyFunctionFlags(FUNC_BlueprintPure));
        }
    }
    TestNull(TEXT("No physical source exposed to listener"),FPortEchoClue::StaticStruct()->FindPropertyByName("Source"));
    TestNull(TEXT("No emitter actor exposed to listener"),FPortEchoClue::StaticStruct()->FindPropertyByName("Instigator"));
    return true;
}
#endif
