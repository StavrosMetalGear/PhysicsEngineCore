// PhysicsEngineCore M5a: shared helpers for the PECrateTest automation tests.
//
// Everything here is independent of the bridge's conversion code: the reference is read from the
// standalone CSV (examples/crate_unreal_reference.cpp, written by the CTest build) and converted to
// Unreal units and axes with this file's own FMatrix implementation of
// designDecisions.conversion (UE = M * PEC, M = [[0, 0, -1], [1, 0, 0], [0, 1, 0]];
// R_UE = M R_PEC M^T; location = 100 * M * p cm).
#pragma once

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

class ACrateTestActor;
class UWorld;
struct FWorldContext;

namespace PECrateTestSupport
{
// One reference row: PEC metres, quaternion (w, x, y, z), velocities, first projectile.
struct FReferenceRow
{
	int32 Tick = -1;
	FVector PecPosition = FVector::ZeroVector;
	double Qw = 1.0;
	double Qx = 0.0;
	double Qy = 0.0;
	double Qz = 0.0;
	FVector PecVelocity = FVector::ZeroVector;
	FVector PecAngularVelocity = FVector::ZeroVector;
	int32 ProjectileCount = 0;
	FVector PecProjectilePosition = FVector::ZeroVector;
};

// Rows of one shot ("center", "offcenter", "offcenter_mirror"), indexed by tick (0..180).
struct FReferenceShot
{
	FString Name;
	TArray<FReferenceRow> Rows;

	const FReferenceRow* FindTick(int32 Tick) const;
	// First tick with a nonzero crate velocity (-1 if none).
	int32 FirstContactTick() const;
};

struct FReference
{
	FString Path;
	TArray<FReferenceShot> Shots;

	const FReferenceShot* FindShot(const FString& Name) const;
};

// FPaths::ProjectDir() + ../../out/phase11-c-api/crate_unreal_reference.csv (absolute, collapsed).
FString ReferenceCsvPath();

// Loads and parses the reference. False with a message naming the file on any problem.
bool LoadReference(FReference& Out, FString& Error);

// The test's own basis map M as a row-vector FMatrix: BasisMatrix().TransformVector(pec) == M * pec.
FMatrix BasisMatrix();

// R_PEC from a PEC quaternion (w, x, y, z), as a row-vector FMatrix acting on PEC vectors.
FMatrix PecRotationMatrix(double W, double X, double Y, double Z);

// R_UE = M R_PEC M^T as an FMatrix, and as an FQuat built from that matrix.
FMatrix ExpectedUnrealRotationMatrix(double W, double X, double Y, double Z);
FQuat ExpectedUnrealRotation(double W, double X, double Y, double Z);

// 100 * M * p (cm).
FVector ExpectedUnrealLocationCm(const FVector& PecMetres);

// Angle (rad) of the rotation taking A to B, computed with atan2 (accurate near zero).
double RotationAngleBetween(const FQuat& A, const FQuat& B);

// Literal face table of designDecisions.conversion, in crate_unreal_bridge::Face order
// (blue, orange, red, cyan, yellow, purple).
constexpr int32 LiteralFaceCount = 6;
FVector LiteralUnrealFaceNormal(int32 Face);
FVector LiteralPecFaceNormal(int32 Face);
const TCHAR* LiteralFaceName(int32 Face);

// The fixed camera location of designDecisions.conversion (starting eye (5, 3, 7) m).
FVector LiteralCameraLocationCm();

// Face index whose displayed normal points most toward Camera; Dot receives that dot product.
int32 FaceTowardCamera(const FQuat& Rotation, const FVector& CrateLocation, const FVector& Camera, double& Dot);

// A game world for the tests: UWorld::CreateWorld(EWorldType::Game) with its own world context,
// InitializeActorsForPlay and BeginPlay (the world settings dispatch BeginPlay because there is no
// game mode). Destroyed (EndPlay on every actor, world and context) in the destructor.
class FTestGameWorld
{
public:
	FTestGameWorld();
	~FTestGameWorld();

	FTestGameWorld(const FTestGameWorld&) = delete;
	FTestGameWorld& operator=(const FTestGameWorld&) = delete;

	UWorld* Get() const { return World; }
	bool HasBegunPlay() const;

	// Spawns an ACrateTestActor at the origin (BeginPlay creates its bridge session).
	ACrateTestActor* SpawnCrate() const;

private:
	UWorld* World = nullptr;
};
} // namespace PECrateTestSupport

#endif // WITH_DEV_AUTOMATION_TESTS
