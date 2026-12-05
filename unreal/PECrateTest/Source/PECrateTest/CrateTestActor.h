// PhysicsEngineCore M5a: ACrateTestActor displays the M4a crate simulated by PhysicsEngineCore.
//
// The actor owns one crate_unreal_bridge session (examples/crate_unreal_bridge.h). PhysicsEngineCore
// steps the scene at its own fixed step (1/60 s); this actor only accumulates real time, asks the
// bridge to step, and copies the bridge's converted (centimetre, Z-up, left-handed) pose into the
// components. It performs no integration, collision or impulse math, and Unreal's rigid-body
// simulation never drives any of its components.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/Actor.h"

#include "CrateTestActor.generated.h"

class UMaterialInterface;
class USceneComponent;
class UStaticMesh;
class UStaticMeshComponent;

namespace crate_unreal_bridge
{
struct Session;
}

// Commands the player (keys 1, 2, R) and the smoke-run hooks can issue.
UENUM()
enum class ECrateCommand : uint8
{
	None,
	ResetAndFireCenter,
	ResetAndFireOffCenter,
	Reset,
};

UCLASS()
class PECRATETEST_API ACrateTestActor : public AActor
{
	GENERATED_BODY()

public:
	static constexpr int32 FaceCount = 6;
	static constexpr int32 StripePlateCount = 4;
	static constexpr int32 ProjectilePoolSize = 8;
	static constexpr int32 MaxStepsPerFrame = 8;
	static constexpr double MaxFrameDeltaSeconds = 0.25;

	ACrateTestActor();

	virtual void BeginPlay() override;
	virtual void EndPlay(const EEndPlayReason::Type EndPlayReason) override;
	virtual void BeginDestroy() override;
	virtual void Tick(float DeltaSeconds) override;

	// Creates the bridge session from assets/street/street_segment.glb (resolved from
	// FPaths::ProjectDir()). Called by BeginPlay; safe to call again. False (logged and shown on
	// screen) when the session cannot be created; the actor then stays idle.
	bool InitializeSession();
	bool HasSession() const { return Session != nullptr; }
	const FString& GetSessionError() const { return SessionError; }
	FString GetStreetAssetPath() const;

	// Scene commands (each also re-displays the post-command state).
	bool ResetScene();
	bool FireCenter();                                  // the center preset, without a reset
	bool FireOffCenter(double LateralOffsetMetres);     // the off-center preset, without a reset
	bool ExecuteCommand(ECrateCommand Command);         // key 1 / 2 / R actions (reset, then fire)

	// Steps the bridge Count times without real time and displays the last step state exactly
	// (alpha 1). Returns the number of successful steps.
	int32 AdvanceFixedSteps(int32 Count);

	// Successful physics steps since the last reset (the bridge's tick counter).
	int64 GetPhysicsTick() const;
	double GetFixedStepSeconds() const { return FixedStepSeconds; }
	double GetAccumulatorSeconds() const { return AccumulatorSeconds; }

	// The transform currently displayed for the crate (world space, centimetres).
	FTransform GetDisplayedCrateTransform() const;
	FVector GetDisplayedCrateLocation() const;
	FQuat GetDisplayedCrateRotation() const;

	// UE local face normal and color of a face (crate_unreal_bridge::Face order: blue, orange, red,
	// cyan, yellow, purple), and the displayed world-space normal of that face.
	static FVector GetLocalFaceNormal(int32 FaceIndex);
	static FLinearColor GetFaceColor(int32 FaceIndex);
	static FString GetFaceName(int32 FaceIndex);
	FVector GetDisplayedFaceNormal(int32 FaceIndex) const;

	// Displayed projectiles (visible pool entries, oldest first).
	int32 GetDisplayedProjectileCount() const;
	FVector GetDisplayedProjectileLocation(int32 Index) const;

	UStaticMeshComponent* GetFacePlate(int32 FaceIndex) const;
	UStaticMeshComponent* GetProjectileComponent(int32 Index) const;
	USceneComponent* GetCrateRoot() const { return CrateRoot; }

	// One-line status from the bridge: tick, last shot, speed, spin, projectiles.
	FString GetStatusLine() const;

private:
	void ConfigureVisual(UStaticMeshComponent* Component) const;
	void CreateMaterials();
	void ShowError(const FString& Message) const;
	bool StepOnce();
	void UpdateDisplay(double Alpha);
	void ApplyCommandLineHooks();
	void DestroySession();

	UPROPERTY(VisibleAnywhere, Category = "PECrate")
	TObjectPtr<USceneComponent> SceneRoot;

	// Receives the crate pose; the face plates and stripe plates are attached to it.
	UPROPERTY(VisibleAnywhere, Category = "PECrate")
	TObjectPtr<USceneComponent> CrateRoot;

	UPROPERTY(VisibleAnywhere, Category = "PECrate")
	TArray<TObjectPtr<UStaticMeshComponent>> FacePlates;

	UPROPERTY(VisibleAnywhere, Category = "PECrate")
	TArray<TObjectPtr<UStaticMeshComponent>> StripePlates;

	UPROPERTY(VisibleAnywhere, Category = "PECrate")
	TArray<TObjectPtr<UStaticMeshComponent>> ProjectilePool;

	UPROPERTY()
	TObjectPtr<UMaterialInterface> BaseMaterial;

	crate_unreal_bridge::Session* Session = nullptr;
	FString SessionError;
	double FixedStepSeconds = 1.0 / 60.0;
	double AccumulatorSeconds = 0.0;
	int32 DisplayedProjectiles = 0;
	bool bMaterialsCreated = false;

	// Non-shipping smoke-run hooks (-PECrateAutoShot, -PECrateAutoShotFrame, -PECrateExitAfterFrames).
	int64 FrameCounter = 0;
	ECrateCommand AutoShotCommand = ECrateCommand::None;
	int64 AutoShotFrame = -1;
	int64 ExitAfterFrames = -1;
	bool bExitRequested = false;
};
