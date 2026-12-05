// PhysicsEngineCore M5a: ACrateTestActor displays the M4a crate simulated by PhysicsEngineCore.
//
// Where transforms are set (the only places this module moves anything):
//   - the constructor places the face plates, stripe plates and projectile spheres at fixed
//     offsets derived from the bridge's face table and scene constants (static geometry);
//   - UpdateDisplay copies the bridge's interpolated crate pose into CrateRoot and the bridge's
//     interpolated projectile locations into the projectile pool.
// Everything else (stepping, launches, contacts, spin) happens inside PhysicsEngineCore.

#include "CrateTestActor.h"

#include "PECrateTest.h"

#include "Components/SceneComponent.h"
#include "Components/StaticMeshComponent.h"
#include "Engine/CollisionProfile.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "HAL/PlatformMisc.h"
#include "Materials/MaterialInstanceDynamic.h"
#include "Materials/MaterialInterface.h"
#include "Misc/CommandLine.h"
#include "Misc/Parse.h"
#include "Misc/Paths.h"
#include "UObject/ConstructorHelpers.h"

#include "examples/crate_unreal_bridge.h"

namespace
{
namespace bridge = crate_unreal_bridge;

constexpr uint64 DebugLineKey = 0x50454372617465ull; // "PECrate"
constexpr double PlateThicknessCm = 2.0;
constexpr double StripeThicknessCm = 0.4;
constexpr double MeshEdgeCm = 100.0;     // Engine BasicShapes Cube edge and Sphere diameter
constexpr int32 MessageCapacity = 512;

FVector ToFVector(const bridge::Vector3& Value)
{
	return FVector(Value.x, Value.y, Value.z);
}

bridge::Face FaceFromIndex(int32 FaceIndex)
{
	return static_cast<bridge::Face>(FMath::Clamp(FaceIndex, 0, bridge::faceCount - 1));
}

FLinearColor ToLinearColor(const bridge::Color& Color)
{
	return FLinearColor(Color.r, Color.g, Color.b, 1.0f);
}

// Index (0, 1, 2) of the only nonzero axis of a face normal.
int32 NormalAxis(const FVector& Normal)
{
	if (Normal.X != 0.0) return 0;
	if (Normal.Y != 0.0) return 1;
	return 2;
}
} // namespace

ACrateTestActor::ACrateTestActor()
{
	PrimaryActorTick.bCanEverTick = true;
	PrimaryActorTick.bStartWithTickEnabled = true;
	PrimaryActorTick.TickGroup = TG_PrePhysics;

	static ConstructorHelpers::FObjectFinder<UStaticMesh> CubeMesh(TEXT("/Engine/BasicShapes/Cube.Cube"));
	static ConstructorHelpers::FObjectFinder<UStaticMesh> SphereMesh(TEXT("/Engine/BasicShapes/Sphere.Sphere"));
	static ConstructorHelpers::FObjectFinder<UMaterialInterface> ShapeMaterial(
		TEXT("/Engine/BasicShapes/BasicShapeMaterial.BasicShapeMaterial"));
	BaseMaterial = ShapeMaterial.Object;

	const bridge::SceneConstants Constants = bridge::sceneConstants();
	FixedStepSeconds = Constants.fixedStepSeconds;

	SceneRoot = CreateDefaultSubobject<USceneComponent>(TEXT("SceneRoot"));
	SceneRoot->SetMobility(EComponentMobility::Movable);
	RootComponent = SceneRoot;

	CrateRoot = CreateDefaultSubobject<USceneComponent>(TEXT("CrateRoot"));
	CrateRoot->SetMobility(EComponentMobility::Movable);
	CrateRoot->SetupAttachment(SceneRoot);

	// Crate half extent in centimetres from the bridge (0.5 m -> 50 cm).
	const double HalfCm = bridge::toUnrealLocationCm(bridge::Vector3{ Constants.crateHalfExtentMetres, 0.0, 0.0 }).y;
	const double EdgeCm = 2.0 * HalfCm;
	const double InsetEdgeCm = EdgeCm - 2.0 * PlateThicknessCm;

	// Six face plates: the X plates cover the full face, the Y plates are inset along X and the Z
	// plates along X and Y, so no two outer surfaces are coplanar (no z-fighting at the edges).
	for (int32 FaceIndex = 0; FaceIndex < FaceCount; ++FaceIndex)
	{
		const FVector Normal = GetLocalFaceNormal(FaceIndex);
		const int32 Axis = NormalAxis(Normal);
		FVector SizeCm(EdgeCm, EdgeCm, EdgeCm);
		if (Axis == 1) SizeCm.X = InsetEdgeCm;
		if (Axis == 2)
		{
			SizeCm.X = InsetEdgeCm;
			SizeCm.Y = InsetEdgeCm;
		}
		SizeCm[Axis] = PlateThicknessCm;

		const FName Name(*FString::Printf(TEXT("Face_%s"), *GetFaceName(FaceIndex)));
		UStaticMeshComponent* Plate = CreateDefaultSubobject<UStaticMeshComponent>(Name);
		Plate->SetStaticMesh(CubeMesh.Object);
		ConfigureVisual(Plate);
		Plate->SetupAttachment(CrateRoot);
		Plate->SetRelativeLocation(Normal * (HalfCm - 0.5 * PlateThicknessCm));
		Plate->SetRelativeScale3D(SizeCm / MeshEdgeCm);
		FacePlates.Add(Plate);
	}

	// White stripe: the band local Y in [stripeLow, stripeHigh] * h, on the +-X and +-Z faces,
	// slightly outside the face plates.
	const double StripeLowCm = bridge::stripeLow() * HalfCm;
	const double StripeHighCm = bridge::stripeHigh() * HalfCm;
	const double StripeCenterY = 0.5 * (StripeLowCm + StripeHighCm);
	const double StripeWidth = StripeHighCm - StripeLowCm;
	const FVector StripeNormals[StripePlateCount] = {
		FVector(1.0, 0.0, 0.0), FVector(-1.0, 0.0, 0.0), FVector(0.0, 0.0, 1.0), FVector(0.0, 0.0, -1.0)
	};
	for (int32 Index = 0; Index < StripePlateCount; ++Index)
	{
		const FVector Normal = StripeNormals[Index];
		const int32 Axis = NormalAxis(Normal);
		FVector SizeCm(EdgeCm, StripeWidth, EdgeCm);
		SizeCm[Axis] = StripeThicknessCm;
		FVector Location = Normal * (HalfCm + 0.5 * StripeThicknessCm);
		Location.Y = StripeCenterY;

		UStaticMeshComponent* Plate = CreateDefaultSubobject<UStaticMeshComponent>(
			FName(*FString::Printf(TEXT("Stripe_%d"), Index)));
		Plate->SetStaticMesh(CubeMesh.Object);
		ConfigureVisual(Plate);
		Plate->SetupAttachment(CrateRoot);
		Plate->SetRelativeLocation(Location);
		Plate->SetRelativeScale3D(SizeCm / MeshEdgeCm);
		StripePlates.Add(Plate);
	}

	// Projectile pool: magenta spheres, radius from the bridge (0.25 m -> 25 cm, scale 0.5).
	const double ProjectileDiameterCm =
		2.0 * bridge::toUnrealLocationCm(bridge::Vector3{ Constants.projectileRadiusMetres, 0.0, 0.0 }).y;
	for (int32 Index = 0; Index < ProjectilePoolSize; ++Index)
	{
		UStaticMeshComponent* Sphere = CreateDefaultSubobject<UStaticMeshComponent>(
			FName(*FString::Printf(TEXT("Projectile_%d"), Index)));
		Sphere->SetStaticMesh(SphereMesh.Object);
		ConfigureVisual(Sphere);
		Sphere->SetupAttachment(SceneRoot);
		Sphere->SetRelativeScale3D(FVector(ProjectileDiameterCm / MeshEdgeCm));
		Sphere->SetVisibility(false);
		ProjectilePool.Add(Sphere);
	}
}

void ACrateTestActor::ConfigureVisual(UStaticMeshComponent* Component) const
{
	Component->SetMobility(EComponentMobility::Movable);
	Component->SetSimulatePhysics(false);
	Component->SetEnableGravity(false);
	Component->SetCollisionProfileName(UCollisionProfile::NoCollision_ProfileName);
	Component->SetCollisionEnabled(ECollisionEnabled::NoCollision);
	Component->SetGenerateOverlapEvents(false);
	Component->SetCanEverAffectNavigation(false);
}

void ACrateTestActor::CreateMaterials()
{
	if (bMaterialsCreated || BaseMaterial == nullptr) return;
	for (int32 FaceIndex = 0; FaceIndex < FacePlates.Num(); ++FaceIndex)
	{
		UMaterialInstanceDynamic* Material = UMaterialInstanceDynamic::Create(BaseMaterial, this);
		Material->SetVectorParameterValue(TEXT("Color"), GetFaceColor(FaceIndex));
		FacePlates[FaceIndex]->SetMaterial(0, Material);
	}
	UMaterialInstanceDynamic* Stripe = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Stripe->SetVectorParameterValue(TEXT("Color"), ToLinearColor(bridge::stripeColor()));
	for (UStaticMeshComponent* Plate : StripePlates) Plate->SetMaterial(0, Stripe);
	UMaterialInstanceDynamic* Projectile = UMaterialInstanceDynamic::Create(BaseMaterial, this);
	Projectile->SetVectorParameterValue(TEXT("Color"), ToLinearColor(bridge::projectileColor()));
	for (UStaticMeshComponent* Sphere : ProjectilePool) Sphere->SetMaterial(0, Projectile);
	bMaterialsCreated = true;
}

void ACrateTestActor::BeginPlay()
{
	Super::BeginPlay();
	CreateMaterials();
	InitializeSession();
#if !UE_BUILD_SHIPPING
	ApplyCommandLineHooks();
#endif
}

void ACrateTestActor::EndPlay(const EEndPlayReason::Type EndPlayReason)
{
	DestroySession();
	Super::EndPlay(EndPlayReason);
}

void ACrateTestActor::BeginDestroy()
{
	DestroySession();
	Super::BeginDestroy();
}

void ACrateTestActor::DestroySession()
{
	if (Session != nullptr)
	{
		bridge::destroySession(Session);
		Session = nullptr;
	}
}

FString ACrateTestActor::GetStreetAssetPath() const
{
	// <repo>/unreal/PECrateTest/ -> <repo>/assets/street/street_segment.glb
	FString Path = FPaths::Combine(FPaths::ProjectDir(), TEXT("../../assets/street/street_segment.glb"));
	Path = FPaths::ConvertRelativePathToFull(Path);
	FPaths::CollapseRelativeDirectories(Path);
	FPaths::MakePlatformFilename(Path);
	return Path;
}

void ACrateTestActor::ShowError(const FString& Message) const
{
	UE_LOG(LogPECrate, Error, TEXT("%s"), *Message);
	if (GEngine != nullptr)
	{
		GEngine->AddOnScreenDebugMessage(DebugLineKey + 1, 3600.0f, FColor::Red, Message);
	}
}

bool ACrateTestActor::InitializeSession()
{
	if (Session != nullptr) return true;
	const FString AssetPath = GetStreetAssetPath();
	char Message[MessageCapacity] = {};
	bridge::Session* Created = nullptr;
	if (!bridge::createSession(TCHAR_TO_UTF8(*AssetPath), Created, Message, MessageCapacity))
	{
		SessionError = FString::Printf(TEXT("PECrate: cannot create the crate session from %s: %s"), *AssetPath,
			UTF8_TO_TCHAR(Message));
		ShowError(SessionError);
		return false;
	}
	Session = Created;
	SessionError.Reset();
	AccumulatorSeconds = 0.0;
	UE_LOG(LogPECrate, Log, TEXT("PECrate: session created from %s (fixed step %.17g s)"), *AssetPath,
		FixedStepSeconds);
	UpdateDisplay(1.0);
	return true;
}

bool ACrateTestActor::ResetScene()
{
	if (Session == nullptr) return false;
	char Message[MessageCapacity] = {};
	if (!bridge::reset(Session, Message, MessageCapacity))
	{
		ShowError(FString::Printf(TEXT("PECrate: reset failed: %s"), UTF8_TO_TCHAR(Message)));
		return false;
	}
	AccumulatorSeconds = 0.0;
	UpdateDisplay(1.0);
	return true;
}

bool ACrateTestActor::FireCenter()
{
	if (Session == nullptr || !bridge::fireCenter(Session)) return false;
	UpdateDisplay(1.0);
	return true;
}

bool ACrateTestActor::FireOffCenter(double LateralOffsetMetres)
{
	if (Session == nullptr || !bridge::fireOffCenter(Session, LateralOffsetMetres)) return false;
	UpdateDisplay(1.0);
	return true;
}

bool ACrateTestActor::ExecuteCommand(ECrateCommand Command)
{
	switch (Command)
	{
	case ECrateCommand::ResetAndFireCenter:
		return ResetScene() && FireCenter();
	case ECrateCommand::ResetAndFireOffCenter:
		return ResetScene() && FireOffCenter(bridge::sceneConstants().offCenterOffsetMetres);
	case ECrateCommand::Reset:
		return ResetScene();
	case ECrateCommand::None:
	default:
		return false;
	}
}

bool ACrateTestActor::StepOnce()
{
	if (Session == nullptr) return false;
	if (!bridge::step(Session))
	{
		ShowError(TEXT("PECrate: physics step failed; the scene stays at its last state (press R to reset)"));
		return false;
	}
	return true;
}

int32 ACrateTestActor::AdvanceFixedSteps(int32 Count)
{
	int32 Done = 0;
	for (int32 Index = 0; Index < Count; ++Index)
	{
		if (!StepOnce()) break;
		++Done;
	}
	AccumulatorSeconds = 0.0;
	UpdateDisplay(1.0);
	return Done;
}

void ACrateTestActor::Tick(float DeltaSeconds)
{
	Super::Tick(DeltaSeconds);
	++FrameCounter;

#if !UE_BUILD_SHIPPING
	if (AutoShotCommand != ECrateCommand::None && FrameCounter == AutoShotFrame)
	{
		ExecuteCommand(AutoShotCommand);
		UE_LOG(LogPECrate, Log, TEXT("PECrate: auto-shot %s at frame %lld"),
			AutoShotCommand == ECrateCommand::ResetAndFireCenter ? TEXT("center") : TEXT("offcenter"), FrameCounter);
	}
#endif

	if (Session != nullptr)
	{
		// Fixed-step accumulator (as in street_demo): at most MaxStepsPerFrame steps, excess dropped.
		AccumulatorSeconds += FMath::Min(static_cast<double>(DeltaSeconds), MaxFrameDeltaSeconds);
		int32 Steps = 0;
		bool bStepFailed = false;
		while (AccumulatorSeconds >= FixedStepSeconds && Steps < MaxStepsPerFrame)
		{
			if (!StepOnce())
			{
				bStepFailed = true;
				break;
			}
			AccumulatorSeconds -= FixedStepSeconds;
			++Steps;
		}
		if (bStepFailed) AccumulatorSeconds = 0.0;
		if (AccumulatorSeconds >= FixedStepSeconds) AccumulatorSeconds = FMath::Fmod(AccumulatorSeconds, FixedStepSeconds);
		UpdateDisplay(FMath::Clamp(AccumulatorSeconds / FixedStepSeconds, 0.0, 1.0));
	}

#if !UE_BUILD_SHIPPING
	if (GEngine != nullptr)
	{
		GEngine->AddOnScreenDebugMessage(DebugLineKey, 0.0f, FColor::White,
			Session != nullptr ? GetStatusLine() : SessionError);
	}
	if (!bExitRequested && ExitAfterFrames > 0 && FrameCounter >= ExitAfterFrames)
	{
		bridge::Status Status;
		if (Session == nullptr || !bridge::status(Session, Status)) Status = bridge::Status();
		UE_LOG(LogPECrate, Log, TEXT("PECrate: exit after %lld frames, tick %llu, crate speed %.6f m/s, spin %.6f rad/s"),
			FrameCounter, static_cast<unsigned long long>(Status.tick), Status.crateSpeedMetresPerSecond,
			Status.crateSpinRadiansPerSecond);
		bExitRequested = true;
		FPlatformMisc::RequestExit(false, TEXT("PECrateExitAfterFrames"));
	}
#endif
}

void ACrateTestActor::UpdateDisplay(double Alpha)
{
	if (Session == nullptr) return;

	bridge::UnrealPose Pose;
	if (bridge::interpolatedCratePose(Session, Alpha, Pose))
	{
		const FQuat Rotation(Pose.rotation.x, Pose.rotation.y, Pose.rotation.z, Pose.rotation.w);
		CrateRoot->SetWorldLocationAndRotation(ToFVector(Pose.locationCm), Rotation, false, nullptr,
			ETeleportType::TeleportPhysics);
	}

	bridge::Vector3 Locations[ProjectilePoolSize];
	std::size_t Count = 0;
	if (!bridge::interpolatedProjectileLocationsCm(Session, Alpha, Locations, ProjectilePoolSize, Count)) Count = 0;
	DisplayedProjectiles = static_cast<int32>(Count);
	for (int32 Index = 0; Index < ProjectilePoolSize; ++Index)
	{
		UStaticMeshComponent* Sphere = ProjectilePool[Index];
		const bool bLive = Index < DisplayedProjectiles;
		if (bLive)
		{
			Sphere->SetWorldLocation(ToFVector(Locations[Index]), false, nullptr, ETeleportType::TeleportPhysics);
		}
		Sphere->SetVisibility(bLive);
	}
}

int64 ACrateTestActor::GetPhysicsTick() const
{
	std::uint64_t Tick = 0;
	if (Session == nullptr || !bridge::tickCount(Session, Tick)) return -1;
	return static_cast<int64>(Tick);
}

FTransform ACrateTestActor::GetDisplayedCrateTransform() const
{
	return CrateRoot->GetComponentTransform();
}

FVector ACrateTestActor::GetDisplayedCrateLocation() const
{
	return CrateRoot->GetComponentLocation();
}

FQuat ACrateTestActor::GetDisplayedCrateRotation() const
{
	return CrateRoot->GetComponentQuat();
}

FVector ACrateTestActor::GetLocalFaceNormal(int32 FaceIndex)
{
	return ToFVector(bridge::unrealLocalFaceNormal(FaceFromIndex(FaceIndex)));
}

FLinearColor ACrateTestActor::GetFaceColor(int32 FaceIndex)
{
	return ToLinearColor(bridge::faceColor(FaceFromIndex(FaceIndex)));
}

FString ACrateTestActor::GetFaceName(int32 FaceIndex)
{
	return UTF8_TO_TCHAR(bridge::faceName(FaceFromIndex(FaceIndex)));
}

FVector ACrateTestActor::GetDisplayedFaceNormal(int32 FaceIndex) const
{
	return GetDisplayedCrateRotation().RotateVector(GetLocalFaceNormal(FaceIndex));
}

int32 ACrateTestActor::GetDisplayedProjectileCount() const
{
	return DisplayedProjectiles;
}

FVector ACrateTestActor::GetDisplayedProjectileLocation(int32 Index) const
{
	if (Index < 0 || Index >= DisplayedProjectiles) return FVector::ZeroVector;
	return ProjectilePool[Index]->GetComponentLocation();
}

UStaticMeshComponent* ACrateTestActor::GetFacePlate(int32 FaceIndex) const
{
	return FacePlates.IsValidIndex(FaceIndex) ? FacePlates[FaceIndex].Get() : nullptr;
}

UStaticMeshComponent* ACrateTestActor::GetProjectileComponent(int32 Index) const
{
	return ProjectilePool.IsValidIndex(Index) ? ProjectilePool[Index].Get() : nullptr;
}

FString ACrateTestActor::GetStatusLine() const
{
	bridge::Status Status;
	if (Session == nullptr || !bridge::status(Session, Status)) return TEXT("PECrate: no session");
	const double TurnsPerSecond = Status.crateSpinRadiansPerSecond / UE_DOUBLE_TWO_PI;
	return FString::Printf(TEXT("PECrate  tick %llu  last shot %s  speed %.2f m/s  spin %.2f rad/s (%.2f turns/s)  projectiles %llu"),
		static_cast<unsigned long long>(Status.tick), UTF8_TO_TCHAR(bridge::shotName(Status.lastShot)),
		Status.crateSpeedMetresPerSecond, Status.crateSpinRadiansPerSecond, TurnsPerSecond,
		static_cast<unsigned long long>(Status.projectileCount));
}

void ACrateTestActor::ApplyCommandLineHooks()
{
	const TCHAR* CommandLine = FCommandLine::Get();
	FString ShotName;
	if (FParse::Value(CommandLine, TEXT("-PECrateAutoShot="), ShotName))
	{
		if (ShotName.Equals(TEXT("center"), ESearchCase::IgnoreCase))
		{
			AutoShotCommand = ECrateCommand::ResetAndFireCenter;
		}
		else if (ShotName.Equals(TEXT("offcenter"), ESearchCase::IgnoreCase))
		{
			AutoShotCommand = ECrateCommand::ResetAndFireOffCenter;
		}
		else
		{
			UE_LOG(LogPECrate, Warning, TEXT("PECrate: unknown -PECrateAutoShot=%s (use center or offcenter)"), *ShotName);
		}
		int64 Frame = 1;
		FParse::Value(CommandLine, TEXT("-PECrateAutoShotFrame="), Frame);
		AutoShotFrame = FMath::Max<int64>(Frame, 1);
	}
	int64 ExitFrames = -1;
	if (FParse::Value(CommandLine, TEXT("-PECrateExitAfterFrames="), ExitFrames) && ExitFrames > 0)
	{
		ExitAfterFrames = ExitFrames;
	}
}
