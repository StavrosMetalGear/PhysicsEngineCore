// PhysicsEngineCore M5a: the PECrateTest module links the prebuilt, Unreal-independent
// crate bridge libraries. They are built by CMake with MSVC 14.44 (the toolset this module
// is built with), not compiled by UnrealBuildTool:
//
//   $vc = "C:\Program Files\Microsoft Visual Studio\18\Community\VC\Auxiliary\Build\vcvars64.bat"
//   cmd /c "`"$vc`" -vcvars_ver=14.44 >nul && cmake -S . -B out/unreal-bridge-v1444 -G Ninja
//       -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe -DPHYSICSCORE_REPOS_DIR=D:/repos
//       && cmake --build out/unreal-bridge-v1444 --target crate_unreal_bridge"
//
// (run from the PhysicsEngineCore repository root, one line in PowerShell).

using System.IO;
using UnrealBuildTool;

public class PECrateTest : ModuleRules
{
	public PECrateTest(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore" });

		// ModuleDirectory = <repo>/unreal/PECrateTest/Source/PECrateTest
		string RepositoryRoot = Path.GetFullPath(Path.Combine(ModuleDirectory, "..", "..", "..", ".."));
		string LibraryDirectory = Path.Combine(RepositoryRoot, "out", "unreal-bridge-v1444");

		// Only examples/crate_unreal_bridge.h is included from the repository.
		PrivateIncludePaths.Add(RepositoryRoot);

		string[] Libraries = new string[]
		{
			"crate_unreal_bridge.lib",
			"street_crate.lib",
			"street_asset.lib",
			"phase17_simulation_world.lib",
		};
		foreach (string Library in Libraries)
		{
			string LibraryPath = Path.Combine(LibraryDirectory, Library);
			if (!File.Exists(LibraryPath))
			{
				throw new BuildException(
					"PECrateTest: missing prebuilt library " + LibraryPath + ". Build it from " + RepositoryRoot +
					" with: cmd /c \"<vcvars64.bat> -vcvars_ver=14.44 >nul && cmake -S . -B out/unreal-bridge-v1444 -G Ninja" +
					" -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_COMPILER=cl.exe -DPHYSICSCORE_REPOS_DIR=D:/repos" +
					" && cmake --build out/unreal-bridge-v1444 --target crate_unreal_bridge\"");
			}
			PublicAdditionalLibraries.Add(LibraryPath);
		}
	}
}
