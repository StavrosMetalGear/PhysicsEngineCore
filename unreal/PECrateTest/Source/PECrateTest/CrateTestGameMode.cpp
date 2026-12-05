// PhysicsEngineCore M5a: spawns the crate actor, the fixed camera and two directional lights.

#include "CrateTestGameMode.h"

#include "PECrateTest.h"

#include "Camera/CameraActor.h"
#include "Camera/CameraComponent.h"
#include "Components/LightComponent.h"
#include "CrateTestActor.h"
#include "CrateTestPlayerController.h"
#include "Engine/DirectionalLight.h"
#include "Engine/World.h"
#include "GameFramework/PlayerController.h"

#include "examples/crate_unreal_bridge.h"

namespace
{
namespace bridge = crate_unreal_bridge;

constexpr float KeyLightLux = 6.0f;
constexpr float FillLightLux = 2.5f;

// Key light travels from behind (-X), the left (-Y) and above the camera toward the crate:
// it lights the blue (-X), cyan (-Y) and yellow (+Z) faces. The fill light travels the opposite
// way and lights the orange (+X), red (+Y) and purple (-Z) faces.
const FVector KeyLightDirection = FVector(1.0, 0.5, -1.0).GetSafeNormal();

ADirectionalLight* SpawnLight(UWorld& World, const FVector& Direction, float Lux, const TCHAR* Label)
{
	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
	ADirectionalLight* Light = World.SpawnActor<ADirectionalLight>(FVector::ZeroVector, Direction.Rotation(), Parameters);
	if (Light == nullptr) return nullptr;
	Light->GetRootComponent()->SetMobility(EComponentMobility::Movable);
	if (ULightComponent* Component = Light->GetLightComponent())
	{
		Component->SetIntensity(Lux);
	}
#if WITH_EDITOR
	Light->SetActorLabel(Label);
#endif
	return Light;
}
} // namespace

ACrateTestGameMode::ACrateTestGameMode()
{
	DefaultPawnClass = nullptr;
	PlayerControllerClass = ACrateTestPlayerController::StaticClass();
}

FVector ACrateTestGameMode::GetCameraLocation()
{
	const bridge::Vector3 Eye = bridge::toUnrealLocationCm(bridge::sceneConstants().startEyeMetres);
	return FVector(Eye.x, Eye.y, Eye.z);
}

FRotator ACrateTestGameMode::GetCameraRotation()
{
	const bridge::SceneConstants Constants = bridge::sceneConstants();
	const bridge::Vector3 Eye = bridge::toUnrealLocationCm(Constants.startEyeMetres);
	const bridge::Vector3 Target = bridge::toUnrealLocationCm(Constants.startTargetMetres);
	return FVector(Target.x - Eye.x, Target.y - Eye.y, Target.z - Eye.z).Rotation();
}

void ACrateTestGameMode::SpawnScene()
{
	UWorld* World = GetWorld();
	if (World == nullptr || CrateActor != nullptr) return;

	FActorSpawnParameters Parameters;
	Parameters.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;

	CrateActor = World->SpawnActor<ACrateTestActor>(FVector::ZeroVector, FRotator::ZeroRotator, Parameters);
	CameraActor = World->SpawnActor<ACameraActor>(GetCameraLocation(), GetCameraRotation(), Parameters);
	if (CameraActor != nullptr)
	{
		CameraActor->GetRootComponent()->SetMobility(EComponentMobility::Movable);
		CameraActor->GetCameraComponent()->bConstrainAspectRatio = false;
	}
	KeyLight = SpawnLight(*World, KeyLightDirection, KeyLightLux, TEXT("PECrateKeyLight"));
	FillLight = SpawnLight(*World, -KeyLightDirection, FillLightLux, TEXT("PECrateFillLight"));

	UE_LOG(LogPECrate, Log, TEXT("PECrate: scene spawned (crate %s, camera at %s looking %s)"),
		CrateActor != nullptr ? TEXT("ok") : TEXT("missing"), *GetCameraLocation().ToString(),
		*GetCameraRotation().Vector().ToString());

	for (FConstPlayerControllerIterator It = World->GetPlayerControllerIterator(); It; ++It)
	{
		ApplyViewTarget(It->Get());
	}
}

void ACrateTestGameMode::StartPlay()
{
	SpawnScene();
	Super::StartPlay();
}

void ACrateTestGameMode::HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer)
{
	// Deliberately no Super call: there is no pawn to spawn or possess.
	ApplyViewTarget(NewPlayer);
}

void ACrateTestGameMode::ApplyViewTarget(APlayerController* Player) const
{
	if (Player == nullptr || CameraActor == nullptr) return;
	Player->SetViewTarget(CameraActor);
}
