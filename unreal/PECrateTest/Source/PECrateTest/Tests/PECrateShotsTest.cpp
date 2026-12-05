// PhysicsEngineCore M5a: PECrateTest.Shots.MatchStandalone compares what ACrateTestActor displays
// with the standalone crate scenario (out/phase11-c-api/crate_unreal_reference.csv) at the
// selected physics ticks of designDecisions.acceptanceReference, for the center, off-center and
// mirrored off-center shots. The reference is converted with the test's own FMatrix
// implementation (PECrateTestSupport), never with the bridge's conversion functions.

#include "CoreMinimal.h"
#include "Misc/AutomationTest.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CrateTestActor.h"
#include "PECrateTestSupport.h"

#include "examples/crate_unreal_bridge.h"

namespace
{
using namespace PECrateTestSupport;

constexpr double LocationToleranceCm = 0.001;
constexpr double AngleToleranceRad = 1e-5;
constexpr int32 ExpectedFirstContactTick = 40;
constexpr int32 SelectedTicks[] = { 0, 39, 40, 41, 75, 110, 180 };
constexpr int32 SpinMeasureTick = 75;                   // angular velocity from ticks 75 -> 76
constexpr double LiteralSpinRadPerSecond = 2.748;       // RB-003 / designDecisions.conversion
constexpr double SpinRelativeTolerance = 1e-3;
constexpr double SpinAxisToleranceDeg = 1.0;
constexpr double LiteralOffCenterMetres = 0.2;
constexpr double FaceDotStrict = 0.9999;
constexpr double FaceDotTurned = 0.99;

enum class EShot
{
	Center,
	OffCenter,
	OffCenterMirror,
};

struct FShotSpec
{
	EShot Shot;
	const TCHAR* ReferenceName;
};

// Expected face toward the camera at a tick, or -1 when the criteria do not name one.
int32 ExpectedFace(EShot Shot, int32 Tick)
{
	constexpr int32 Blue = 0, Orange = 1, Red = 2, Cyan = 3;
	if (Tick == 0 || Tick == 39) return Blue;
	switch (Shot)
	{
	case EShot::Center: return Blue;
	case EShot::OffCenter: return Tick == 75 ? Cyan : (Tick == 110 ? Orange : -1);
	case EShot::OffCenterMirror: return Tick == 75 ? Red : -1;
	}
	return -1;
}
} // namespace

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FPECrateShotsMatchStandaloneTest, "PECrateTest.Shots.MatchStandalone",
	EAutomationTestFlags_ApplicationContextMask | EAutomationTestFlags::ProductFilter)

bool FPECrateShotsMatchStandaloneTest::RunTest(const FString& Parameters)
{
	FReference Reference;
	FString Error;
	if (!LoadReference(Reference, Error))
	{
		AddError(Error);
		return false;
	}
	AddInfo(FString::Printf(TEXT("reference: %s"), *Reference.Path));

	const double Offset = crate_unreal_bridge::sceneConstants().offCenterOffsetMetres;
	TestEqual(TEXT("off-center preset offset (m)"), Offset, LiteralOffCenterMetres);

	FTestGameWorld World;
	if (!TestTrue(TEXT("test game world has begun play"), World.HasBegunPlay())) return false;

	const FShotSpec Shots[] = {
		{ EShot::Center, TEXT("center") },
		{ EShot::OffCenter, TEXT("offcenter") },
		{ EShot::OffCenterMirror, TEXT("offcenter_mirror") },
	};
	for (const FShotSpec& Spec : Shots)
	{
		const FReferenceShot* Shot = Reference.FindShot(Spec.ReferenceName);
		if (Shot == nullptr)
		{
			AddError(FString::Printf(TEXT("reference %s has no rows for shot '%s'"), *Reference.Path, Spec.ReferenceName));
			continue;
		}
		const int32 FirstContact = Shot->FirstContactTick();
		AddInfo(FString::Printf(TEXT("%s: first contact tick read from the reference: %d"), Spec.ReferenceName, FirstContact));
		TestEqual(FString::Printf(TEXT("%s: first contact tick"), Spec.ReferenceName), FirstContact, ExpectedFirstContactTick);

		ACrateTestActor* Crate = World.SpawnCrate();
		if (!TestNotNull(FString::Printf(TEXT("%s: spawned ACrateTestActor"), Spec.ReferenceName), Crate)) continue;
		if (!TestTrue(FString::Printf(TEXT("%s: bridge session (%s)"), Spec.ReferenceName, *Crate->GetSessionError()),
				Crate->HasSession()))
		{
			Crate->Destroy();
			continue;
		}

		bool bFired = Crate->ResetScene();
		switch (Spec.Shot)
		{
		case EShot::Center: bFired = bFired && Crate->FireCenter(); break;
		case EShot::OffCenter: bFired = bFired && Crate->FireOffCenter(Offset); break;
		case EShot::OffCenterMirror: bFired = bFired && Crate->FireOffCenter(-Offset); break;
		}
		TestTrue(FString::Printf(TEXT("%s: reset and fire"), Spec.ReferenceName), bFired);
		TestEqual(FString::Printf(TEXT("%s: physics tick after the launch"), Spec.ReferenceName), Crate->GetPhysicsTick(),
			int64(0));

		double MaxLocationError = 0.0;
		double MaxAngleError = 0.0;
		double MaxProjectileError = 0.0;
		FVector StartLocation = FVector::ZeroVector;
		FQuat StartRotation = FQuat::Identity;
		const FReferenceRow* StartRow = nullptr;

		for (const int32 Tick : SelectedTicks)
		{
			const int64 Needed = Tick - Crate->GetPhysicsTick();
			if (Needed > 0) Crate->AdvanceFixedSteps(static_cast<int32>(Needed));
			if (!TestEqual(FString::Printf(TEXT("%s: physics tick"), Spec.ReferenceName), Crate->GetPhysicsTick(), int64(Tick)))
			{
				break;
			}
			const FReferenceRow* Row = Shot->FindTick(Tick);
			if (Row == nullptr)
			{
				AddError(FString::Printf(TEXT("reference %s has no tick %d for shot '%s'"), *Reference.Path, Tick,
					Spec.ReferenceName));
				break;
			}

			const FTransform Displayed = Crate->GetDisplayedCrateTransform();
			const FVector Location = Displayed.GetLocation();
			const FQuat Rotation = Displayed.GetRotation();
			const FVector ExpectedLocation = ExpectedUnrealLocationCm(Row->PecPosition);
			const FQuat ExpectedRotation = ExpectedUnrealRotation(Row->Qw, Row->Qx, Row->Qy, Row->Qz);
			const double LocationError = FVector::Distance(Location, ExpectedLocation);
			const double AngleError = RotationAngleBetween(Rotation, ExpectedRotation);
			MaxLocationError = FMath::Max(MaxLocationError, LocationError);
			MaxAngleError = FMath::Max(MaxAngleError, AngleError);
			TestTrue(FString::Printf(TEXT("%s tick %d: location %s vs reference %s, error %.3g cm <= %.3g cm"),
						 Spec.ReferenceName, Tick, *Location.ToString(), *ExpectedLocation.ToString(), LocationError,
						 LocationToleranceCm),
				LocationError <= LocationToleranceCm);
			TestTrue(FString::Printf(TEXT("%s tick %d: orientation error %.3g rad <= %.3g rad"), Spec.ReferenceName, Tick,
						 AngleError, AngleToleranceRad),
				AngleError <= AngleToleranceRad);

			// The first projectile (shown at the same converted position).
			if (Row->ProjectileCount > 0)
			{
				if (TestTrue(FString::Printf(TEXT("%s tick %d: a projectile is displayed"), Spec.ReferenceName, Tick),
						Crate->GetDisplayedProjectileCount() >= 1))
				{
					const double ProjectileError = FVector::Distance(Crate->GetDisplayedProjectileLocation(0),
						ExpectedUnrealLocationCm(Row->PecProjectilePosition));
					MaxProjectileError = FMath::Max(MaxProjectileError, ProjectileError);
					TestTrue(FString::Printf(TEXT("%s tick %d: projectile error %.3g cm <= %.3g cm"), Spec.ReferenceName,
								 Tick, ProjectileError, LocationToleranceCm),
						ProjectileError <= LocationToleranceCm);
				}
			}

			if (Tick == 0)
			{
				StartLocation = Location;
				StartRotation = Rotation;
				StartRow = Row;
			}

			// Center shot: straight along +X, no rotation, at every selected tick.
			if (Spec.Shot == EShot::Center)
			{
				const FVector Delta = Location - StartLocation;
				TestTrue(FString::Printf(TEXT("center tick %d: |dY| %.3g cm and |dZ| %.3g cm <= 0.001 cm"), Tick,
							 FMath::Abs(Delta.Y), FMath::Abs(Delta.Z)),
					FMath::Abs(Delta.Y) <= 0.001 && FMath::Abs(Delta.Z) <= 0.001);
				const double AngleFromStart = RotationAngleBetween(StartRotation, Rotation);
				TestTrue(FString::Printf(TEXT("center tick %d: angle from the start %.3g rad <= 1e-5 rad"), Tick,
							 AngleFromStart),
					AngleFromStart <= 1e-5);
			}

			// Face toward the fixed camera.
			const int32 WantedFace = ExpectedFace(Spec.Shot, Tick);
			if (WantedFace >= 0)
			{
				double Dot = 0.0;
				const int32 Face = FaceTowardCamera(Rotation, Location, LiteralCameraLocationCm(), Dot);
				const double MinDot = (Tick == 0 || Tick == 39 || Spec.Shot == EShot::Center) ? FaceDotStrict : FaceDotTurned;
				AddInfo(FString::Printf(TEXT("%s tick %d: face toward the camera %s (dot %.6f)"), Spec.ReferenceName, Tick,
					LiteralFaceName(Face), Dot));
				TestEqual(FString::Printf(TEXT("%s tick %d: face toward the camera"), Spec.ReferenceName, Tick),
					FString(LiteralFaceName(Face)), FString(LiteralFaceName(WantedFace)));
				TestTrue(FString::Printf(TEXT("%s tick %d: dot %.6f >= %.4f"), Spec.ReferenceName, Tick, Dot, MinDot),
					Dot >= MinDot);
			}

			// Off-center shots: angular velocity from two successive displayed rotations.
			if (Tick == SpinMeasureTick && Spec.Shot != EShot::Center)
			{
				const FQuat Before = Crate->GetDisplayedCrateRotation();
				Crate->AdvanceFixedSteps(1);
				const FQuat After = Crate->GetDisplayedCrateRotation();
				FQuat Step = After * Before.Inverse(); // world-frame rotation of one physics step
				Step.Normalize();
				if (Step.W < 0.0) Step = -Step;
				FVector Axis;
				double Angle = 0.0;
				Step.ToAxisAndAngle(Axis, Angle);
				const double Magnitude = Angle / Crate->GetFixedStepSeconds();
				const FVector WantedAxis = Spec.Shot == EShot::OffCenter ? FVector(0.0, 0.0, -1.0) : FVector(0.0, 0.0, 1.0);
				const double AxisErrorDeg =
					FMath::RadiansToDegrees(FMath::Acos(FMath::Clamp(FVector::DotProduct(Axis, WantedAxis), -1.0, 1.0)));
				const double Relative = FMath::Abs(Magnitude - LiteralSpinRadPerSecond) / LiteralSpinRadPerSecond;
				AddInfo(FString::Printf(TEXT("%s ticks 75 -> 76: angular velocity %.6f rad/s about %s (axis error %.4f deg)"),
					Spec.ReferenceName, Magnitude, *Axis.ToString(), AxisErrorDeg));
				TestTrue(FString::Printf(TEXT("%s: spin axis within %.1f deg of %s (error %.4f deg)"), Spec.ReferenceName,
							 SpinAxisToleranceDeg, *WantedAxis.ToString(), AxisErrorDeg),
					AxisErrorDeg <= SpinAxisToleranceDeg);
				TestTrue(FString::Printf(TEXT("%s: spin %.6f rad/s within %.0e relative of %.3f (relative %.3g)"),
							 Spec.ReferenceName, Magnitude, SpinRelativeTolerance, LiteralSpinRadPerSecond, Relative),
					Relative <= SpinRelativeTolerance);
			}

			if (Tick == 180 && StartRow != nullptr)
			{
				const FVector Delta = Location - StartLocation;
				if (Spec.Shot == EShot::Center)
				{
					// Reference forward displacement: along PEC -Z, which is UE +X; times 100 for cm.
					const double ReferenceForwardCm = 100.0 * -(Row->PecPosition.Z - StartRow->PecPosition.Z);
					AddInfo(FString::Printf(TEXT("center ticks 0 -> 180: dX %.6f cm, reference %.6f cm"), Delta.X,
						ReferenceForwardCm));
					TestTrue(FString::Printf(TEXT("center: dX %.6f cm equals 100 x reference displacement %.6f cm within 0.001 cm"),
								 Delta.X, ReferenceForwardCm),
						FMath::Abs(Delta.X - ReferenceForwardCm) <= 0.001);
					TestTrue(FString::Printf(TEXT("center: dX %.6f cm in [540, 580] cm"), Delta.X),
						Delta.X >= 540.0 && Delta.X <= 580.0);
				}
				else
				{
					AddInfo(FString::Printf(TEXT("%s ticks 0 -> 180: dX %.6f cm"), Spec.ReferenceName, Delta.X));
					TestTrue(FString::Printf(TEXT("%s: forward (+X) displacement %.6f cm is positive"), Spec.ReferenceName,
								 Delta.X),
						Delta.X > 0.0);
				}
			}
		}

		AddInfo(FString::Printf(TEXT("%s: largest location error %.3g cm (tolerance %.3g cm), largest orientation error "
									 "%.3g rad (tolerance %.3g rad), largest projectile error %.3g cm"),
			Spec.ReferenceName, MaxLocationError, LocationToleranceCm, MaxAngleError, AngleToleranceRad, MaxProjectileError));
		Crate->Destroy();
	}

	return !HasAnyErrors();
}

#endif // WITH_DEV_AUTOMATION_TESTS
