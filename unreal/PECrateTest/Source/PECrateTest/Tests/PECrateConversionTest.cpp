// PhysicsEngineCore M5a: PECrateTest.Conversion.AxesAndScale checks the literal anchors of
// designDecisions.conversion through FVector and FQuat, as the actor uses them.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CrateTestActor.h"
#include "CrateTestGameMode.h"
#include "PECrateTestSupport.h"

#include "examples/crate_unreal_bridge.h"

namespace
{
namespace bridge = crate_unreal_bridge;
using namespace PECrateTestSupport;

FVector ToFVector(const bridge::Vector3& Value)
{
	return FVector(Value.x, Value.y, Value.z);
}

// The quaternion as the actor builds it from the bridge (FQuat(X, Y, Z, W)).
FQuat ToFQuat(const bridge::UnrealQuaternion& Value)
{
	return FQuat(Value.x, Value.y, Value.z, Value.w);
}

FVector BridgeLocationCm(double X, double Y, double Z)
{
	bridge::Vector3 Pec;
	Pec.x = X;
	Pec.y = Y;
	Pec.z = Z;
	return ToFVector(bridge::toUnrealLocationCm(Pec));
}

bool ExactlyEqual(const FVector& A, const FVector& B)
{
	return A.X == B.X && A.Y == B.Y && A.Z == B.Z;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPECrateConversionAxesAndScaleTest, "PECrateTest.Conversion.AxesAndScale",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPECrateConversionAxesAndScaleTest::RunTest(const FString& Parameters)
{
	// Positions (exact, in double): PEC metres -> UE centimetres.
	struct FAnchor
	{
		FVector Pec;
		FVector Ue;
		const TCHAR* Label;
	};
	const FAnchor Anchors[] = {
		{ FVector(1.0, 0.0, 0.0), FVector(0.0, 100.0, 0.0), TEXT("PEC +X 1 m") },
		{ FVector(0.0, 1.0, 0.0), FVector(0.0, 0.0, 100.0), TEXT("PEC +Y 1 m") },
		{ FVector(0.0, 0.0, 1.0), FVector(-100.0, 0.0, 0.0), TEXT("PEC +Z 1 m") },
		{ FVector(5.0, 3.0, 0.0), FVector(0.0, 500.0, 300.0), TEXT("crate start") },
		{ FVector(5.0, 3.0, 7.0), FVector(-700.0, 500.0, 300.0), TEXT("starting eye") },
	};
	for (const FAnchor& Anchor : Anchors)
	{
		const FVector Actual = BridgeLocationCm(Anchor.Pec.X, Anchor.Pec.Y, Anchor.Pec.Z);
		AddInfo(FString::Printf(TEXT("%s: PEC %s m -> UE %s cm (expected %s)"), Anchor.Label, *Anchor.Pec.ToString(),
			*Actual.ToString(), *Anchor.Ue.ToString()));
		TestTrue(FString::Printf(TEXT("%s converts exactly to %s cm"), Anchor.Label, *Anchor.Ue.ToString()),
			ExactlyEqual(Actual, Anchor.Ue));
		// The test's own matrix agrees with the literal (guards the reference conversion itself).
		TestTrue(FString::Printf(TEXT("%s: the test's FMatrix conversion equals the literal"), Anchor.Label),
			ExactlyEqual(ExpectedUnrealLocationCm(Anchor.Pec), Anchor.Ue));
	}

	// Starting eye as used by the scene's camera and as stated in the bridge's scene constants.
	const FVector Eye = ToFVector(bridge::toUnrealLocationCm(bridge::sceneConstants().startEyeMetres));
	TestTrue(TEXT("scene starting eye is exactly (-700, 500, 300) cm"), ExactlyEqual(Eye, LiteralCameraLocationCm()));
	TestTrue(TEXT("game mode camera location is exactly (-700, 500, 300) cm"),
		ExactlyEqual(ACrateTestGameMode::GetCameraLocation(), LiteralCameraLocationCm()));
	const FVector CameraForward = ACrateTestGameMode::GetCameraRotation().Vector();
	TestTrue(FString::Printf(TEXT("game mode camera looks along UE +X (forward %s)"), *CameraForward.ToString()),
		CameraForward.Equals(FVector(1.0, 0.0, 0.0), 1e-9));

	// Linear velocity: center-shot 2.4 m/s along PEC -Z -> 240 cm/s along UE +X.
	{
		bridge::Vector3 Velocity;
		Velocity.z = -2.4;
		const FVector Ue = ToFVector(bridge::toUnrealVelocityCmPerSecond(Velocity));
		TestTrue(FString::Printf(TEXT("2.4 m/s along PEC -Z -> 240 cm/s along UE +X (got %s)"), *Ue.ToString()),
			ExactlyEqual(Ue, FVector(240.0, 0.0, 0.0)));
	}

	// Orientation: PEC 90 deg about +Y (maps +X to -Z) -> UE -90 deg about +Z (maps +Y to +X).
	{
		const double Half = UE_DOUBLE_HALF_PI * 0.5;
		bridge::PecQuaternion Pec;
		Pec.w = FMath::Cos(Half);
		Pec.x = 0.0;
		Pec.y = FMath::Sin(Half);
		Pec.z = 0.0;
		const FQuat Actual = ToFQuat(bridge::toUnrealRotation(Pec));
		const FQuat Expected(FVector::UpVector, -UE_DOUBLE_HALF_PI);
		const FQuat Literal(0.0, 0.0, -FMath::Sin(Half), FMath::Cos(Half));
		AddInfo(FString::Printf(TEXT("PEC 90 deg about +Y -> FQuat(%.17g, %.17g, %.17g, %.17g)"), Actual.X, Actual.Y,
			Actual.Z, Actual.W));
		TestTrue(TEXT("rotation equals FQuat(UpVector, -PI/2) within 1e-6"), Actual.Equals(Expected, 1e-6));
		TestTrue(TEXT("rotation equals FQuat(0, 0, -sin 45, cos 45) within 1e-6"), Actual.Equals(Literal, 1e-6));
		const FVector Rotated = Actual.RotateVector(FVector(0.0, 1.0, 0.0));
		TestTrue(FString::Printf(TEXT("rotation maps UE +Y to UE +X within 1e-6 (got %s)"), *Rotated.ToString()),
			Rotated.Equals(FVector(1.0, 0.0, 0.0), 1e-6));
		// The test's own FMatrix conversion of the same PEC rotation.
		const FQuat FromMatrix = ExpectedUnrealRotation(Pec.w, Pec.x, Pec.y, Pec.z);
		TestTrue(TEXT("the test's FMatrix conversion of the same rotation equals FQuat(UpVector, -PI/2) within 1e-6"),
			RotationAngleBetween(FromMatrix, Expected) <= 1e-6);
	}

	// Angular velocity: +2.748 rad/s about PEC +Y -> -2.748 rad/s about UE +Z.
	{
		bridge::Vector3 Spin;
		Spin.y = 2.748;
		const FVector Ue = ToFVector(bridge::toUnrealAngularVelocity(Spin));
		TestTrue(FString::Printf(TEXT("+2.748 rad/s about PEC +Y -> -2.748 rad/s about UE +Z (got %s)"), *Ue.ToString()),
			ExactlyEqual(Ue, FVector(0.0, 0.0, -2.748)));
	}

	// Face table: each UE local face normal is M times the PEC face normal, and the actor and the
	// bridge use the same table.
	const FMatrix M = BasisMatrix();
	for (int32 Face = 0; Face < LiteralFaceCount; ++Face)
	{
		const FVector UeLiteral = LiteralUnrealFaceNormal(Face);
		const FVector PecLiteral = LiteralPecFaceNormal(Face);
		const TCHAR* Name = LiteralFaceName(Face);
		TestTrue(FString::Printf(TEXT("%s: M * PEC %s == UE %s"), Name, *PecLiteral.ToString(), *UeLiteral.ToString()),
			ExactlyEqual(M.TransformVector(PecLiteral), UeLiteral));
		TestTrue(FString::Printf(TEXT("%s: actor local face normal is UE %s"), Name, *UeLiteral.ToString()),
			ExactlyEqual(ACrateTestActor::GetLocalFaceNormal(Face), UeLiteral));
		TestTrue(FString::Printf(TEXT("%s: bridge PEC face normal is %s"), Name, *PecLiteral.ToString()),
			ExactlyEqual(ToFVector(bridge::pecLocalFaceNormal(static_cast<bridge::Face>(Face))), PecLiteral));
		TestEqual(FString::Printf(TEXT("face %d name"), Face), ACrateTestActor::GetFaceName(Face), FString(Name));
	}

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
