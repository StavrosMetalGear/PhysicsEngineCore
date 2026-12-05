// PhysicsEngineCore M5a: PECrateTest.Link.Anchor proves that the prebuilt bridge libraries
// link into this module and that the conversion symbols resolve.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#include "examples/crate_unreal_bridge.h"

#if WITH_DEV_AUTOMATION_TESTS

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPECrateLinkAnchorTest, "PECrateTest.Link.Anchor",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPECrateLinkAnchorTest::RunTest(const FString& Parameters)
{
	// Crate start in PhysicsEngineCore metres (Y up, right-handed).
	crate_unreal_bridge::Vector3 Pec;
	Pec.x = 5.0;
	Pec.y = 3.0;
	Pec.z = 0.0;

	const crate_unreal_bridge::Vector3 Ue = crate_unreal_bridge::toUnrealLocationCm(Pec);
	const FVector Location(Ue.x, Ue.y, Ue.z);
	const FVector Expected(0.0, 500.0, 300.0);

	AddInfo(FString::Printf(TEXT("PEC (5, 3, 0) m -> UE (%.17g, %.17g, %.17g) cm"), Location.X, Location.Y, Location.Z));
	const bool bExact = Location.X == Expected.X && Location.Y == Expected.Y && Location.Z == Expected.Z;
	TestTrue(TEXT("toUnrealLocationCm(5, 3, 0) is exactly FVector(0, 500, 300)"), bExact);
	return bExact;
}

#endif // WITH_DEV_AUTOMATION_TESTS
