// PhysicsEngineCore M5a: shared helpers for the PECrateTest automation tests (see the header).

#include "PECrateTestSupport.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "CrateTestActor.h"

#include "Engine/Engine.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/WorldSettings.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"
#include "UObject/Package.h"

namespace PECrateTestSupport
{
const FReferenceRow* FReferenceShot::FindTick(int32 Tick) const
{
	for (const FReferenceRow& Row : Rows)
	{
		if (Row.Tick == Tick) return &Row;
	}
	return nullptr;
}

int32 FReferenceShot::FirstContactTick() const
{
	for (const FReferenceRow& Row : Rows)
	{
		if (Row.PecVelocity.X != 0.0 || Row.PecVelocity.Y != 0.0 || Row.PecVelocity.Z != 0.0) return Row.Tick;
	}
	return -1;
}

const FReferenceShot* FReference::FindShot(const FString& Name) const
{
	for (const FReferenceShot& Shot : Shots)
	{
		if (Shot.Name == Name) return &Shot;
	}
	return nullptr;
}

FString ReferenceCsvPath()
{
	FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("../../out/phase11-c-api/crate_unreal_reference.csv"));
	Path = FPaths::ConvertRelativePathToFull(Path);
	FPaths::CollapseRelativeDirectories(Path);
	return Path;
}

bool LoadReference(FReference& Out, FString& Error)
{
	Out = FReference();
	Out.Path = ReferenceCsvPath();
	TArray<FString> Lines;
	if (!FPaths::FileExists(Out.Path) || !FFileHelper::LoadFileToStringArray(Lines, *Out.Path))
	{
		Error = FString::Printf(TEXT("reference CSV %s is missing or unreadable; build and run the standalone CTest "
			"(test_crate_unreal_reference) in out/phase11-c-api first"), *Out.Path);
		return false;
	}
	if (Lines.Num() < 2)
	{
		Error = FString::Printf(TEXT("reference CSV %s has no data rows"), *Out.Path);
		return false;
	}

	TArray<FString> Header;
	Lines[0].TrimStartAndEnd().ParseIntoArray(Header, TEXT(","), false);
	auto Column = [&Header](const TCHAR* Name) { return Header.IndexOfByKey(FString(Name)); };
	const TCHAR* Required[] = { TEXT("shot"), TEXT("tick"), TEXT("crate_px"), TEXT("crate_py"), TEXT("crate_pz"),
		TEXT("crate_qw"), TEXT("crate_qx"), TEXT("crate_qy"), TEXT("crate_qz"), TEXT("crate_vx"), TEXT("crate_vy"),
		TEXT("crate_vz"), TEXT("crate_wx"), TEXT("crate_wy"), TEXT("crate_wz"), TEXT("projectile_count"),
		TEXT("projectile_px"), TEXT("projectile_py"), TEXT("projectile_pz") };
	for (const TCHAR* Name : Required)
	{
		if (Column(Name) == INDEX_NONE)
		{
			Error = FString::Printf(TEXT("reference CSV %s has no column '%s'"), *Out.Path, Name);
			return false;
		}
	}

	for (int32 LineIndex = 1; LineIndex < Lines.Num(); ++LineIndex)
	{
		const FString Line = Lines[LineIndex].TrimStartAndEnd();
		if (Line.IsEmpty()) continue;
		TArray<FString> Fields;
		Line.ParseIntoArray(Fields, TEXT(","), false);
		if (Fields.Num() != Header.Num())
		{
			Error = FString::Printf(TEXT("reference CSV %s line %d has %d fields, expected %d"), *Out.Path,
				LineIndex + 1, Fields.Num(), Header.Num());
			return false;
		}
		auto Number = [&Fields, &Column](const TCHAR* Name) { return FCString::Atod(*Fields[Column(Name)]); };

		FReferenceRow Row;
		Row.Tick = FCString::Atoi(*Fields[Column(TEXT("tick"))]);
		Row.PecPosition = FVector(Number(TEXT("crate_px")), Number(TEXT("crate_py")), Number(TEXT("crate_pz")));
		Row.Qw = Number(TEXT("crate_qw"));
		Row.Qx = Number(TEXT("crate_qx"));
		Row.Qy = Number(TEXT("crate_qy"));
		Row.Qz = Number(TEXT("crate_qz"));
		Row.PecVelocity = FVector(Number(TEXT("crate_vx")), Number(TEXT("crate_vy")), Number(TEXT("crate_vz")));
		Row.PecAngularVelocity = FVector(Number(TEXT("crate_wx")), Number(TEXT("crate_wy")), Number(TEXT("crate_wz")));
		Row.ProjectileCount = FCString::Atoi(*Fields[Column(TEXT("projectile_count"))]);
		if (Row.ProjectileCount > 0)
		{
			Row.PecProjectilePosition =
				FVector(Number(TEXT("projectile_px")), Number(TEXT("projectile_py")), Number(TEXT("projectile_pz")));
		}

		const FString ShotName = Fields[Column(TEXT("shot"))];
		FReferenceShot* Shot = Out.Shots.FindByPredicate([&ShotName](const FReferenceShot& S) { return S.Name == ShotName; });
		if (Shot == nullptr)
		{
			Shot = &Out.Shots.AddDefaulted_GetRef();
			Shot->Name = ShotName;
		}
		Shot->Rows.Add(Row);
	}
	return true;
}

FMatrix BasisMatrix()
{
	// Row i is the image of PEC basis vector i: +X -> UE +Y, +Y -> UE +Z, +Z -> UE -X.
	return FMatrix(FVector(0.0, 1.0, 0.0), FVector(0.0, 0.0, 1.0), FVector(-1.0, 0.0, 0.0), FVector::ZeroVector);
}

FMatrix PecRotationMatrix(double W, double X, double Y, double Z)
{
	// Column-vector rotation matrix of a unit quaternion; the FMatrix rows are its columns
	// (the images of the PEC basis vectors), because FMatrix transforms row vectors.
	const double R00 = 1.0 - 2.0 * (Y * Y + Z * Z);
	const double R01 = 2.0 * (X * Y - W * Z);
	const double R02 = 2.0 * (X * Z + W * Y);
	const double R10 = 2.0 * (X * Y + W * Z);
	const double R11 = 1.0 - 2.0 * (X * X + Z * Z);
	const double R12 = 2.0 * (Y * Z - W * X);
	const double R20 = 2.0 * (X * Z - W * Y);
	const double R21 = 2.0 * (Y * Z + W * X);
	const double R22 = 1.0 - 2.0 * (X * X + Y * Y);
	return FMatrix(FVector(R00, R10, R20), FVector(R01, R11, R21), FVector(R02, R12, R22), FVector::ZeroVector);
}

FMatrix ExpectedUnrealRotationMatrix(double W, double X, double Y, double Z)
{
	// Row vectors compose left to right: UE -> PEC (M^T), rotate (R_PEC), PEC -> UE (M).
	const FMatrix M = BasisMatrix();
	return M.GetTransposed() * PecRotationMatrix(W, X, Y, Z) * M;
}

FQuat ExpectedUnrealRotation(double W, double X, double Y, double Z)
{
	FQuat Result(ExpectedUnrealRotationMatrix(W, X, Y, Z));
	Result.Normalize();
	return Result;
}

FVector ExpectedUnrealLocationCm(const FVector& PecMetres)
{
	return BasisMatrix().TransformVector(PecMetres) * 100.0;
}

double RotationAngleBetween(const FQuat& A, const FQuat& B)
{
	FQuat Delta = A.Inverse() * B;
	Delta.Normalize();
	const double VectorLength = FMath::Sqrt(Delta.X * Delta.X + Delta.Y * Delta.Y + Delta.Z * Delta.Z);
	return 2.0 * FMath::Atan2(VectorLength, FMath::Abs(Delta.W));
}

FVector LiteralUnrealFaceNormal(int32 Face)
{
	static const FVector Normals[LiteralFaceCount] = {
		FVector(-1.0, 0.0, 0.0), // blue, faces the starting camera
		FVector(1.0, 0.0, 0.0),  // orange
		FVector(0.0, 1.0, 0.0),  // red
		FVector(0.0, -1.0, 0.0), // cyan
		FVector(0.0, 0.0, 1.0),  // yellow
		FVector(0.0, 0.0, -1.0), // purple
	};
	return Normals[FMath::Clamp(Face, 0, LiteralFaceCount - 1)];
}

FVector LiteralPecFaceNormal(int32 Face)
{
	static const FVector Normals[LiteralFaceCount] = {
		FVector(0.0, 0.0, 1.0),  // blue
		FVector(0.0, 0.0, -1.0), // orange
		FVector(1.0, 0.0, 0.0),  // red
		FVector(-1.0, 0.0, 0.0), // cyan
		FVector(0.0, 1.0, 0.0),  // yellow
		FVector(0.0, -1.0, 0.0), // purple
	};
	return Normals[FMath::Clamp(Face, 0, LiteralFaceCount - 1)];
}

const TCHAR* LiteralFaceName(int32 Face)
{
	static const TCHAR* Names[LiteralFaceCount] = {
		TEXT("blue"), TEXT("orange"), TEXT("red"), TEXT("cyan"), TEXT("yellow"), TEXT("purple")
	};
	return Names[FMath::Clamp(Face, 0, LiteralFaceCount - 1)];
}

FVector LiteralCameraLocationCm()
{
	return FVector(-700.0, 500.0, 300.0);
}

int32 FaceTowardCamera(const FQuat& Rotation, const FVector& CrateLocation, const FVector& Camera, double& Dot)
{
	const FVector ToCamera = (Camera - CrateLocation).GetSafeNormal();
	int32 Best = 0;
	Dot = -2.0;
	for (int32 Face = 0; Face < LiteralFaceCount; ++Face)
	{
		const double Value = FVector::DotProduct(Rotation.RotateVector(LiteralUnrealFaceNormal(Face)), ToCamera);
		if (Value > Dot)
		{
			Dot = Value;
			Best = Face;
		}
	}
	return Best;
}

FTestGameWorld::FTestGameWorld()
{
	const FName WorldName =
		MakeUniqueObjectName(nullptr, UWorld::StaticClass(), TEXT("PECrateTestWorld"), EUniqueObjectNameOptions::GloballyUnique);
	FWorldContext& Context = GEngine->CreateNewWorldContext(EWorldType::Game);
	World = UWorld::CreateWorld(EWorldType::Game, false, WorldName, GetTransientPackage());
	World->AddToRoot();
	Context.SetCurrentWorld(World);
	World->InitializeActorsForPlay(FURL());
	World->BeginPlay();
	// Without a game mode UWorld::BeginPlay does not dispatch BeginPlay; the world settings do.
	if (!World->GetBegunPlay() && World->GetWorldSettings() != nullptr)
	{
		World->GetWorldSettings()->NotifyBeginPlay();
	}
}

FTestGameWorld::~FTestGameWorld()
{
	if (World == nullptr) return;
	if (World->AreActorsInitialized())
	{
		for (AActor* Actor : FActorRange(World))
		{
			if (Actor != nullptr) Actor->RouteEndPlay(EEndPlayReason::LevelTransition);
		}
	}
	GEngine->ShutdownWorldNetDriver(World);
	World->DestroyWorld(true);
	World->SetPhysicsScene(nullptr);
	GEngine->DestroyWorldContext(World);
	World->RemoveFromRoot();
	World = nullptr;
}

bool FTestGameWorld::HasBegunPlay() const
{
	return World != nullptr && World->GetBegunPlay();
}

ACrateTestActor* FTestGameWorld::SpawnCrate() const
{
	if (World == nullptr) return nullptr;
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	return World->SpawnActor<ACrateTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, Parameters);
}
} // namespace PECrateTestSupport

#endif // WITH_DEV_AUTOMATION_TESTS
