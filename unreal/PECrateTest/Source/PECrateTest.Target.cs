// PhysicsEngineCore M5a: game target for the crate integration test.

using UnrealBuildTool;

public class PECrateTestTarget : TargetRules
{
	public PECrateTestTarget(TargetInfo Target) : base(Target)
	{
		Type = TargetType.Game;
		DefaultBuildSettings = BuildSettingsVersion.V5;
		IncludeOrderVersion = EngineIncludeOrderVersion.Unreal5_6;
		// Same MSVC toolset as the prebuilt PhysicsEngineCore libraries (out/unreal-bridge-v1444).
		WindowsPlatform.CompilerVersion = "14.44.35207";
		ExtraModuleNames.Add("PECrateTest");
	}
}
