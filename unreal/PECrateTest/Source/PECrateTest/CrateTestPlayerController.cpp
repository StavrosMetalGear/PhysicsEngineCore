// PhysicsEngineCore M5a: keys 1, 2 and R reset the crate scene and fire the M4a shots.

#include "CrateTestPlayerController.h"

#include "PECrateTest.h"

#include "Components/InputComponent.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "InputCoreTypes.h"

ECrateCommand CrateCommandForKey(const FKey& Key)
{
	if (Key == EKeys::One) return ECrateCommand::ResetAndFireCenter;
	if (Key == EKeys::Two) return ECrateCommand::ResetAndFireOffCenter;
	if (Key == EKeys::R) return ECrateCommand::Reset;
	return ECrateCommand::None;
}

ACrateTestPlayerController::ACrateTestPlayerController()
{
	// The game mode sets the fixed camera as the view target; nothing is possessed.
	bAutoManageActiveCameraTarget = false;
	bShowMouseCursor = false;
}

TArray<FKey> ACrateTestPlayerController::GetCrateKeys()
{
	return { EKeys::One, EKeys::Two, EKeys::R };
}

void ACrateTestPlayerController::BindCrateKeys(UInputComponent& Input, ACrateTestPlayerController& Controller)
{
	for (const FKey& Key : GetCrateKeys())
	{
		Input.BindKey(Key, IE_Pressed, &Controller, &ACrateTestPlayerController::HandleCrateKey);
	}
}

void ACrateTestPlayerController::SetupInputComponent()
{
	Super::SetupInputComponent();
	if (InputComponent != nullptr)
	{
		BindCrateKeys(*InputComponent, *this);
	}
}

ACrateTestActor* ACrateTestPlayerController::FindCrateActor() const
{
	UWorld* World = GetWorld();
	if (World == nullptr) return nullptr;
	for (TActorIterator<ACrateTestActor> It(World); It; ++It)
	{
		return *It;
	}
	return nullptr;
}

bool ACrateTestPlayerController::HandleCrateKeyPress(const FKey& Key)
{
	const ECrateCommand Command = CrateCommandForKey(Key);
	if (Command == ECrateCommand::None) return false;
	ACrateTestActor* Crate = FindCrateActor();
	if (Crate == nullptr)
	{
		UE_LOG(LogPECrate, Warning, TEXT("PECrate: key %s pressed but there is no crate actor"), *Key.ToString());
		return false;
	}
	const bool bDone = Crate->ExecuteCommand(Command);
	UE_LOG(LogPECrate, Log, TEXT("PECrate: key %s -> %s"), *Key.ToString(), bDone ? TEXT("done") : TEXT("failed"));
	return bDone;
}

void ACrateTestPlayerController::HandleCrateKey(FKey Key)
{
	HandleCrateKeyPress(Key);
}
