# PhysicsEngineCore M5a: creates /Game/Maps/CrateTest (Content/Maps/CrateTest.umap) headlessly.
#
# An empty level (no hand-placed actors) whose World Settings GameMode override is
# ACrateTestGameMode; the game mode spawns the crate actor, camera and lights at play start.
# Run from the repository root (PowerShell, one line):
#
#   & "D:\Epic Games\UE_5.6\Engine\Binaries\Win64\UnrealEditor-Cmd.exe"
#     "D:\repos\PhysicsEngineCore\unreal\PECrateTest\PECrateTest.uproject" -run=pythonscript
#     "-script=D:\repos\PhysicsEngineCore\unreal\PECrateTest\Scripts\create_crate_level.py"
#     -unattended -nullrhi -nosplash
#
# Re-running it replaces the map with a freshly created one. The script prints lines starting
# with "PECrateLevel:" and raises on any failure.

import unreal

MAP_PATH = "/Game/Maps/CrateTest"
GAME_MODE_CLASS = "/Script/PECrateTest.CrateTestGameMode"


def report(message):
    unreal.log("PECrateLevel: " + message)


def main():
    game_mode = unreal.load_class(None, GAME_MODE_CLASS)
    if game_mode is None:
        raise RuntimeError("PECrateLevel: cannot load " + GAME_MODE_CLASS + " (is the PECrateTest module built?)")

    if unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        report("replacing existing " + MAP_PATH)
        if not unreal.EditorAssetLibrary.delete_asset(MAP_PATH):
            raise RuntimeError("PECrateLevel: cannot delete existing " + MAP_PATH)

    level_editor = unreal.get_editor_subsystem(unreal.LevelEditorSubsystem)
    if not level_editor.new_level(MAP_PATH):
        raise RuntimeError("PECrateLevel: new_level failed for " + MAP_PATH)

    world = unreal.get_editor_subsystem(unreal.UnrealEditorSubsystem).get_editor_world()
    if world is None:
        raise RuntimeError("PECrateLevel: no editor world after new_level")
    settings = world.get_world_settings()
    settings.set_editor_property("default_game_mode", game_mode)

    actors = unreal.get_editor_subsystem(unreal.EditorActorSubsystem).get_all_level_actors()
    placed = [a for a in actors if not isinstance(a, (unreal.WorldSettings, unreal.Brush))]
    names = ", ".join(a.get_class().get_name() for a in placed)
    report("level actors other than WorldSettings/Brush: %d (%s)" % (len(placed), names))
    if placed:
        raise RuntimeError("PECrateLevel: the new level is expected to be empty")

    if not level_editor.save_current_level():
        raise RuntimeError("PECrateLevel: save_current_level failed")
    if not unreal.EditorAssetLibrary.does_asset_exist(MAP_PATH):
        raise RuntimeError("PECrateLevel: " + MAP_PATH + " does not exist after saving")

    check = settings.get_editor_property("default_game_mode")
    report("saved " + MAP_PATH + " with GameMode override " + (check.get_path_name() if check else "None"))


main()
