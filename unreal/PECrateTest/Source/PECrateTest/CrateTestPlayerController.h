// PhysicsEngineCore M5a: keys 1, 2 and R reset the crate scene and fire the M4a shots.
#pragma once

#include "CoreMinimal.h"
#include "GameFramework/PlayerController.h"
#include "InputCoreTypes.h"

#include "CrateTestActor.h"

#include "CrateTestPlayerController.generated.h"

class UInputComponent;

// Pure key-to-command mapping used by the key bindings and by the tests:
// One -> ResetAndFireCenter, Two -> ResetAndFireOffCenter, R -> Reset, anything else -> None.
PECRATETEST_API ECrateCommand CrateCommandForKey(const FKey& Key);

UCLASS()
class PECRATETEST_API ACrateTestPlayerController : public APlayerController
{
	GENERATED_BODY()

public:
	ACrateTestPlayerController();

	// The keys bound by BindCrateKeys (press only).
	static TArray<FKey> GetCrateKeys();

	// Binds keys 1, 2 and R (IE_Pressed) on Input to Controller.HandleCrateKey.
	static void BindCrateKeys(UInputComponent& Input, ACrateTestPlayerController& Controller);

	// Performs the action of a crate key on the level's ACrateTestActor. False when the key has no
	// command, there is no crate actor, or the command failed.
	bool HandleCrateKeyPress(const FKey& Key);

	ACrateTestActor* FindCrateActor() const;

protected:
	virtual void SetupInputComponent() override;

private:
	void HandleCrateKey(FKey Key);
};
