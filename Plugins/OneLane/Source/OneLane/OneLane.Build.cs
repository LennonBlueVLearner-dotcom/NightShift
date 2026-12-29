using UnrealBuildTool;

public class OneLane : ModuleRules
{
    public OneLane(ReadOnlyTargetRules Target) : base(Target)
    {
        PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
        PublicDependencyModuleNames.AddRange(new[] { "Core", "CoreUObject", "Engine" });
        PrivateDependencyModuleNames.AddRange(new[] { "AIModule", "NavigationSystem" });
    }
}
