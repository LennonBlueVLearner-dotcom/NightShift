#include "ShadeWatchComponents.h"

#if WITH_DEV_AUTOMATION_TESTS
#include "Misc/AutomationTest.h"

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShadeWatchTimingTest,"HushDock.ShadeWatch.TimeIntegration",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FShadeWatchTimingTest::RunTest(const FString& Parameters)
{
    // A const C++ member with outputs can silently become a pure K2 node.
    // Scan must not retrace per consumer, and Advance mutates the caller's memory.
    for (const FName N : {FName("Scan"), FName("Advance"), FName("DrawSight")})
    {
        const auto* Func=UShadeObserverComponent::StaticClass()->FindFunctionByName(N);
        TestTrue(*FString::Printf(TEXT("%s has execution pins"),*N.ToString()),
            Func && Func->HasAnyFunctionFlags(FUNC_BlueprintCallable) && !Func->HasAnyFunctionFlags(FUNC_BlueprintPure));
    }
    auto* Eye=NewObject<UShadeObserverComponent>();
    FShadeReading Lit,Hidden;
    Lit.Evidence=1;
    Lit.StrongestPoint=FVector(10,20,155);
    for(int Hz : {15,30,60,90,120})
    {
        FShadeMemory M;
        int Count=0;
        for(int I=0;I<Hz;++I)
        {
            Eye->Advance(Lit,1.f/Hz,M);
            Count+=M.bJustDetected?1:0;
        }
        TestEqual(TEXT("One detection per acquisition"),Count,1);
        Eye->Advance(Hidden,Eye->GraceSeconds+.5f*Eye->ClearSeconds,M);
        TestTrue(TEXT("Grace applies to only part of the frame"),FMath::IsNearlyEqual(M.Suspicion,.5f));
        TestTrue(TEXT("Hysteresis"),M.bDetected);
        Eye->Advance(Hidden,10.f,M);
        TestTrue(TEXT("Clear and forget"),M.bJustLost && !M.bHasLastSeenPoint && !M.bDetected);
    }
    return true;
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FShadeWatchLightTest,"HushDock.ShadeWatch.ConeAndRange",
    EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FShadeWatchLightTest::RunTest(const FString& Parameters)
{
    auto* Lamp=NewObject<UShadeLightComponent>();
    Lamp->bSpot=true;
    Lamp->RangeCm=100;
    FVector Out;
    TestEqual(TEXT("No light behind"),Lamp->UnshadowedAt(FVector(-30,0,0),Out),0.f);
    TestEqual(TEXT("Smooth radial falloff"),Lamp->UnshadowedAt(FVector(50,0,0),Out),.5625f);
    TestEqual(TEXT("Range is finite"),Lamp->UnshadowedAt(FVector(101,0,0),Out),0.f);
    Lamp->bEnabled=false;
    TestEqual(TEXT("Disabled"),Lamp->UnshadowedAt(FVector(10,0,0),Out),0.f);
#if WITH_EDITOR
    TestTrue(TEXT("Subsystem is a blueprint type"),UShadeWatchSubsystem::StaticClass()->HasMetaData(TEXT("BlueprintType")));
    TestTrue(TEXT("Target spawnable"),UShadeTargetComponent::StaticClass()->HasMetaData(TEXT("BlueprintSpawnableComponent")));
#endif
    return true;
}
#endif
