// PhysicsEngineCore M5a: spawns the crate actor, the fixed camera and two directional lights.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/GameModeBase.h"

#include "CrateTestGameMode.generated.h"

class ACameraActor;
class ACrateTestActor;
class ADirectionalLight;

UCLASS()
class PECRATETEST_API ACrateTestGameMode : public AGameModeBase
{
	GENERATED_BODY()

public:
	ACrateTestGameMode();

	virtual void StartPlay() override;

	// Converted starting eye (PEC (5, 3, 7) m -> UE (-700, 500, 300) cm) and view direction (+X),
	// both from the bridge.
	static FVector GetCameraLocation();
	static FRotator GetCameraRotation();

	// Spawns the crate actor, camera and lights once; called by StartPlay.
	void SpawnScene();

	ACrateTestActor* GetCrateActor() const { return CrateActor; }
	ACameraActor* GetCameraActor() const { return CameraActor; }

protected:
	// No pawn: the player only gets the fixed camera as view target.
	virtual void HandleStartingNewPlayer_Implementation(APlayerController* NewPlayer) override;

private:
	void ApplyViewTarget(APlayerController* Player) const;

	UPROPERTY()
	TObjectPtr<ACrateTestActor> CrateActor;

	UPROPERTY()
	TObjectPtr<ACameraActor> CameraActor;

	UPROPERTY()
	TObjectPtr<ADirectionalLight> KeyLight;

	UPROPERTY()
	TObjectPtr<ADirectionalLight> FillLight;
};
