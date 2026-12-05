# ╔══════════════════════════════════════════════════════════════════════════════╗
#  PhysicsEngineCore — Unified physics engine aggregating all 8 submodules
#
#  Compiles all physics source files from every submodule directly into a
#  single static library (PhysicsEngine).  This avoids duplicate-target
#  conflicts from each submodule's imgui_lib / implot_lib / GUI executable.
#
#  Submodules:
#    QuantumCore, ClassicalMechanicsCore, ElectrodynamicsCore,
#    FluidDynamicsCore, NuclearCore, OpticsCore, SolidStateCore,
#    ThermodynamicsCore
#
#  Produces:
#    PhysicsEngine  — static library (all physics + async + coupling)
# ╚══════════════════════════════════════════════════════════════════════════════╝

cmake_minimum_required(VERSION 3.15)
project(PhysicsEngineCore VERSION 1.0.0 LANGUAGES CXX)

include(CMakePackageConfigHelpers)

option(PHYSICSCORE_ENABLE_STRICT_WARNINGS
       "Enable strict warnings for PhysicsEngine-owned sources and tests"
       OFF)
option(PHYSICSCORE_ENABLE_C_API_CHECKS
       "Build and run the representative C11 API consumer test"
       OFF)

if(PHYSICSCORE_ENABLE_C_API_CHECKS)
    enable_language(C)
endif()

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ── Submodule root paths ─────────────────────────────────────────────────────
set(PHYSICSCORE_REPOS_DIR "${CMAKE_CURRENT_SOURCE_DIR}/.." CACHE PATH
    "Directory containing the PhysicsCore sibling repositories")
get_filename_component(PHYSICSCORE_REPOS_DIR "${PHYSICSCORE_REPOS_DIR}" ABSOLUTE)

set(PHYSICSCORE_REQUIRED_REPOS
    QuantumCore
    ClassicalMechanicsCore
    ElectrodynamicsCore
    FluidDynamicsCore
    NuclearCore
    OpticsCore
    SolidStateCore
    ThermodynamicsCore
)

foreach(REPO_NAME IN LISTS PHYSICSCORE_REQUIRED_REPOS)
    if(NOT IS_DIRECTORY "${PHYSICSCORE_REPOS_DIR}/${REPO_NAME}")
        message(FATAL_ERROR
            "Required sibling repository '${REPO_NAME}' was not found at "
            "'${PHYSICSCORE_REPOS_DIR}/${REPO_NAME}'. Set PHYSICSCORE_REPOS_DIR "
            "to the directory containing all eight PhysicsCore repositories.")
    endif()
endforeach()

set(QUANTUM_DIR         "${PHYSICSCORE_REPOS_DIR}/QuantumCore")
set(CLASSICAL_DIR       "${PHYSICSCORE_REPOS_DIR}/ClassicalMechanicsCore")
set(EM_DIR              "${PHYSICSCORE_REPOS_DIR}/ElectrodynamicsCore")
set(FLUID_DIR           "${PHYSICSCORE_REPOS_DIR}/FluidDynamicsCore")
set(NUCLEAR_DIR         "${PHYSICSCORE_REPOS_DIR}/NuclearCore")
set(OPTICS_DIR          "${PHYSICSCORE_REPOS_DIR}/OpticsCore")
set(SOLIDSTATE_DIR      "${PHYSICSCORE_REPOS_DIR}/SolidStateCore")
set(THERMAL_DIR         "${PHYSICSCORE_REPOS_DIR}/ThermodynamicsCore")

# ── Eigen (header-only, bundled in QuantumCore and SolidStateCore) ───────────
set(EIGEN_DIR "${QUANTUM_DIR}/Eigen")

# ── Physics source files from each submodule ─────────────────────────────────
# Each submodule is compiled as a separate OBJECT library to avoid header
# name collisions (e.g. both QuantumCore and ClassicalMechanicsCore define
# NumericalSolver.h with different classes).

# Helper macro: create an OBJECT library for a physics module
macro(add_physics_module NAME DIR)
    add_library(${NAME}_obj OBJECT ${ARGN})
    target_include_directories(${NAME}_obj PRIVATE ${DIR})
    target_include_directories(${NAME}_obj PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
    if(MSVC)
        target_compile_definitions(${NAME}_obj PRIVATE _USE_MATH_DEFINES NOMINMAX)
        target_compile_options(${NAME}_obj PRIVATE /W3)
    else()
        target_compile_options(${NAME}_obj PRIVATE -Wall -Wextra -pedantic)
    endif()
    set_target_properties(${NAME}_obj PROPERTIES CXX_STANDARD 17 CXX_STANDARD_REQUIRED ON)
endmacro()

# 1. QuantumCore
add_physics_module(Quantum ${QUANTUM_DIR}
    ${QUANTUM_DIR}/QuantumParticle.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/QuantumParticleCompatibility.cpp
    ${QUANTUM_DIR}/NumericalSolver.cpp
    ${QUANTUM_DIR}/quantum_c_api.cpp
)
target_include_directories(Quantum_obj PRIVATE ${EIGEN_DIR})

# 2. ClassicalMechanicsCore
add_physics_module(Classical ${CLASSICAL_DIR}
    ${CLASSICAL_DIR}/ClassicalParticle.cpp
    ${CLASSICAL_DIR}/NumericalSolver.cpp
    ${CLASSICAL_DIR}/classical_c_api.cpp
)

# 3. ElectrodynamicsCore
add_physics_module(EM ${EM_DIR}
    ${EM_DIR}/EMField.cpp
    ${EM_DIR}/NumericalSolverEM.cpp
    ${EM_DIR}/em_c_api.cpp
)

# 4. FluidDynamicsCore
add_physics_module(Fluid ${FLUID_DIR}
    ${FLUID_DIR}/FluidSystem.cpp
    ${FLUID_DIR}/NumericalSolverFD.cpp
    ${FLUID_DIR}/fluid_c_api.cpp
)

# 5. NuclearCore
add_physics_module(Nuclear ${NUCLEAR_DIR}
    ${NUCLEAR_DIR}/NuclearSystem.cpp
    ${NUCLEAR_DIR}/NumericalSolverNuc.cpp
    ${NUCLEAR_DIR}/nuclear_c_api.cpp
)

# 6. OpticsCore
add_physics_module(Optics ${OPTICS_DIR}
    ${OPTICS_DIR}/OpticalSystem.cpp
    ${OPTICS_DIR}/NumericalSolverOpt.cpp
    ${OPTICS_DIR}/optics_c_api.cpp
)

# 7. SolidStateCore
add_physics_module(SolidState ${SOLIDSTATE_DIR}
    ${SOLIDSTATE_DIR}/SolidStateSystem.cpp
    ${SOLIDSTATE_DIR}/NumericalSolverSS.cpp
    ${SOLIDSTATE_DIR}/solidstate_c_api.cpp
)
target_include_directories(SolidState_obj PRIVATE ${SOLIDSTATE_DIR}/Eigen)

# 8. ThermodynamicsCore
add_physics_module(Thermal ${THERMAL_DIR}
    ${THERMAL_DIR}/ThermoSystem.cpp
    ${THERMAL_DIR}/NumericalSolverTD.cpp
    ${THERMAL_DIR}/thermo_c_api.cpp
)

# ── Engine glue sources ──────────────────────────────────────────────────────
set(ENGINE_SOURCES
    PhysicsEngine.cpp
    PhysicsAsync.cpp
    PhysicsCoupling.cpp
)

set(ENGINE_HEADERS
    PhysicsEngine.h
    PhysicsMetadata.h
    PhysicsEngine_export.h
    PhysicsAsync.h
    PhysicsCoupling.h
)

# ── PhysicsEngine unified static library ─────────────────────────────────────
add_library(PhysicsEngine STATIC
    ${ENGINE_SOURCES}
    ${ENGINE_HEADERS}
    $<TARGET_OBJECTS:Quantum_obj>
    $<TARGET_OBJECTS:Classical_obj>
    $<TARGET_OBJECTS:EM_obj>
    $<TARGET_OBJECTS:Fluid_obj>
    $<TARGET_OBJECTS:Nuclear_obj>
    $<TARGET_OBJECTS:Optics_obj>
    $<TARGET_OBJECTS:SolidState_obj>
    $<TARGET_OBJECTS:Thermal_obj>
)

target_include_directories(PhysicsEngine PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}>
    $<BUILD_INTERFACE:${QUANTUM_DIR}>
    $<BUILD_INTERFACE:${CLASSICAL_DIR}>
    $<BUILD_INTERFACE:${EM_DIR}>
    $<BUILD_INTERFACE:${FLUID_DIR}>
    $<BUILD_INTERFACE:${NUCLEAR_DIR}>
    $<BUILD_INTERFACE:${OPTICS_DIR}>
    $<BUILD_INTERFACE:${SOLIDSTATE_DIR}>
    $<BUILD_INTERFACE:${THERMAL_DIR}>
    $<BUILD_INTERFACE:${EIGEN_DIR}>
    $<BUILD_INTERFACE:${SOLIDSTATE_DIR}/Eigen>
    $<INSTALL_INTERFACE:include>
)

set(PHYSICSENGINE_PUBLIC_HEADERS
    PhysicsEngine.h
    PhysicsMetadata.h
    PhysicsEngine_export.h
    PhysicsAsync.h
    PhysicsCoupling.h
    ${QUANTUM_DIR}/quantum_c_api.h
    ${QUANTUM_DIR}/QuantumExport.h
    ${CLASSICAL_DIR}/classical_c_api.h
    ${CLASSICAL_DIR}/ClassicalExport.h
    ${EM_DIR}/em_c_api.h
    ${EM_DIR}/EMExport.h
    ${CMAKE_CURRENT_SOURCE_DIR}/fluid_c_api.h
    ${FLUID_DIR}/FluidExport.h
    ${NUCLEAR_DIR}/nuclear_c_api.h
    ${NUCLEAR_DIR}/NuclearExport.h
    ${OPTICS_DIR}/optics_c_api.h
    ${OPTICS_DIR}/OpticsExport.h
    ${SOLIDSTATE_DIR}/solidstate_c_api.h
    ${THERMAL_DIR}/thermo_c_api.h
    ${THERMAL_DIR}/ThermoExport.h
)

install(TARGETS PhysicsEngine
    EXPORT PhysicsEngineTargets
    ARCHIVE DESTINATION lib
    INCLUDES DESTINATION include
)
install(FILES ${PHYSICSENGINE_PUBLIC_HEADERS} DESTINATION include)
install(DIRECTORY include/physics DESTINATION include)

install(EXPORT PhysicsEngineTargets
    FILE PhysicsEngineTargets.cmake
    NAMESPACE PhysicsEngine::
    DESTINATION lib/cmake/PhysicsEngine
)

configure_package_config_file(
    ${CMAKE_CURRENT_SOURCE_DIR}/cmake/PhysicsEngineConfig.cmake.in
    ${CMAKE_CURRENT_BINARY_DIR}/PhysicsEngineConfig.cmake
    INSTALL_DESTINATION lib/cmake/PhysicsEngine
)
write_basic_package_version_file(
    ${CMAKE_CURRENT_BINARY_DIR}/PhysicsEngineConfigVersion.cmake
    VERSION ${PROJECT_VERSION}
    COMPATIBILITY SameMajorVersion
)
install(FILES
    ${CMAKE_CURRENT_BINARY_DIR}/PhysicsEngineConfig.cmake
    ${CMAKE_CURRENT_BINARY_DIR}/PhysicsEngineConfigVersion.cmake
    DESTINATION lib/cmake/PhysicsEngine
)

# ── Automated tests ───────────────────────────────────────────────────────────
enable_testing()
add_library(test_api_compat_cpp OBJECT tests/test_api_compat_cpp.cpp)
target_link_libraries(test_api_compat_cpp PRIVATE PhysicsEngine)
add_library(test_metadata_header_cpp OBJECT tests/test_metadata_header_cpp.cpp)
target_link_libraries(test_metadata_header_cpp PRIVATE PhysicsEngine)
add_library(test_engine_api_baseline_cpp OBJECT tests/test_engine_api_baseline.cpp)
target_link_libraries(test_engine_api_baseline_cpp PRIVATE PhysicsEngine)
add_library(test_capability_baseline_cpp OBJECT tests/test_capability_baseline.cpp)
target_link_libraries(test_capability_baseline_cpp PRIVATE PhysicsEngine)
add_library(test_quantum_callback_baseline_cpp OBJECT tests/test_quantum_callback_baseline.cpp)
target_link_libraries(test_quantum_callback_baseline_cpp PRIVATE PhysicsEngine)

if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND CMAKE_CXX_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
    add_library(test_quantum_record_layout_cpp OBJECT tests/test_quantum_record_layout_cpp.cpp)
    target_link_libraries(test_quantum_record_layout_cpp PRIVATE PhysicsEngine)
endif()

if(PHYSICSCORE_ENABLE_C_API_CHECKS)
    add_library(test_metadata_header_c OBJECT tests/test_metadata_header_c.c)
    set_target_properties(test_metadata_header_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(test_metadata_header_c PRIVATE PhysicsEngine)

    add_library(test_engine_api_baseline_c OBJECT tests/test_engine_api_baseline.c)
    set_target_properties(test_engine_api_baseline_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(test_engine_api_baseline_c PRIVATE PhysicsEngine)

    add_library(test_capability_baseline_c OBJECT tests/test_capability_baseline.c)
    set_target_properties(test_capability_baseline_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(test_capability_baseline_c PRIVATE PhysicsEngine)

    add_library(test_quantum_callback_baseline_c OBJECT tests/test_quantum_callback_baseline.c)
    set_target_properties(test_quantum_callback_baseline_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(test_quantum_callback_baseline_c PRIVATE PhysicsEngine)

    if(CMAKE_C_COMPILER_ID STREQUAL "MSVC" AND CMAKE_C_COMPILER_ARCHITECTURE_ID STREQUAL "x64")
        add_library(test_quantum_record_layout_c OBJECT tests/test_quantum_record_layout_c.c)
        set_target_properties(test_quantum_record_layout_c PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
        target_link_libraries(test_quantum_record_layout_c PRIVATE PhysicsEngine)
    endif()

    add_executable(test_api_compat_c tests/test_api_compat_c.c)
    set_target_properties(test_api_compat_c PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(test_api_compat_c PRIVATE PhysicsEngine)
    add_test(NAME test_api_compat_c COMMAND test_api_compat_c)

    add_executable(test_quantum_callback_contract tests/test_quantum_callback_contract.c)
    set_target_properties(test_quantum_callback_contract PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON LINKER_LANGUAGE CXX)
    target_link_libraries(test_quantum_callback_contract PRIVATE PhysicsEngine)
    add_test(NAME test_quantum_callback_contract COMMAND test_quantum_callback_contract)

    add_executable(test_async_c_contract tests/test_async_c_contract.c)
    set_target_properties(test_async_c_contract PROPERTIES
        C_STANDARD 11
        C_STANDARD_REQUIRED ON
        LINKER_LANGUAGE CXX
    )
    target_link_libraries(test_async_c_contract PRIVATE PhysicsEngine)
    add_test(NAME test_async_c_contract COMMAND test_async_c_contract)
    set_tests_properties(test_async_c_contract PROPERTIES TIMEOUT 30)

    add_executable(test_async_mixed_contract tests/test_async_mixed_contract.cpp tests/test_async_c_compat_client.c)
    set_target_properties(test_async_mixed_contract PROPERTIES C_STANDARD 11 C_STANDARD_REQUIRED ON)
    target_link_libraries(test_async_mixed_contract PRIVATE PhysicsEngine)
    add_test(NAME test_async_mixed_contract COMMAND test_async_mixed_contract)
    set_tests_properties(test_async_mixed_contract PROPERTIES TIMEOUT 30)
endif()

if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tests/test_quantum.cpp")
    add_executable(test_quantum tests/test_quantum.cpp)
    target_link_libraries(test_quantum PRIVATE PhysicsEngine)
    target_include_directories(test_quantum PRIVATE
        ${CMAKE_CURRENT_SOURCE_DIR}
        ${QUANTUM_DIR}
        ${CLASSICAL_DIR}
        ${EM_DIR}
        ${FLUID_DIR}
        ${NUCLEAR_DIR}
        ${OPTICS_DIR}
        ${SOLIDSTATE_DIR}
        ${THERMAL_DIR}
    )
    add_test(NAME test_quantum COMMAND test_quantum)
endif()

if(MSVC)
    target_compile_definitions(PhysicsEngine PUBLIC _USE_MATH_DEFINES NOMINMAX)
    target_compile_options(PhysicsEngine PRIVATE /W3)
    if(PHYSICSCORE_ENABLE_STRICT_WARNINGS)
        target_compile_options(PhysicsEngine PRIVATE /W4 /WX)
    endif()
else()
    target_compile_options(PhysicsEngine PRIVATE -Wall -Wextra -pedantic)
    if(PHYSICSCORE_ENABLE_STRICT_WARNINGS)
        target_compile_options(PhysicsEngine PRIVATE -Werror)
    endif()
endif()

set_target_properties(PhysicsEngine PROPERTIES
    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED ON
    ARCHIVE_OUTPUT_DIRECTORY "${CMAKE_BINARY_DIR}/lib"
)

# ── Smoke test executable ─────────────────────────────────────────────────────
add_executable(PhysicsEngineTest main.cpp)
target_link_libraries(PhysicsEngineTest PRIVATE PhysicsEngine)
target_include_directories(PhysicsEngineTest PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${QUANTUM_DIR}
    ${CLASSICAL_DIR}
    ${EM_DIR}
    ${FLUID_DIR}
    ${NUCLEAR_DIR}
    ${OPTICS_DIR}
    ${SOLIDSTATE_DIR}
    ${THERMAL_DIR}
    ${EIGEN_DIR}
    ${SOLIDSTATE_DIR}/Eigen
)

# ── Unified API integration test ─────────────────────────────────────────────
add_library(phase17_simulation_world STATIC experimental/SimulationWorld.cpp)
target_include_directories(phase17_simulation_world PUBLIC ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(phase17_simulation_world PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)

add_library(phase17_replay_example STATIC examples/simulation_replay.cpp examples/simulation_replay_file.cpp)
target_link_libraries(phase17_replay_example PUBLIC phase17_simulation_world)

add_executable(test_simulation_replay_format tests/test_simulation_replay_format.cpp)
target_link_libraries(test_simulation_replay_format PRIVATE phase17_replay_example)
add_test(NAME test_simulation_replay_format COMMAND test_simulation_replay_format)

add_executable(test_simulation_replay_file tests/test_simulation_replay_file.cpp)
target_link_libraries(test_simulation_replay_file PRIVATE phase17_replay_example)
add_test(NAME test_simulation_replay_file COMMAND test_simulation_replay_file)

add_executable(test_simulation_replay_playback tests/test_simulation_replay_playback.cpp)
target_link_libraries(test_simulation_replay_playback PRIVATE phase17_replay_example)
add_test(NAME test_simulation_replay_playback COMMAND test_simulation_replay_playback)

add_executable(test_simulation_replay_camera tests/test_simulation_replay_camera.cpp)
target_link_libraries(test_simulation_replay_camera PRIVATE phase17_replay_example)
add_test(NAME test_simulation_replay_camera COMMAND test_simulation_replay_camera)

add_executable(test_simulation_replay_selection tests/test_simulation_replay_selection.cpp)
target_link_libraries(test_simulation_replay_selection PRIVATE phase17_replay_example)
add_test(NAME test_simulation_replay_selection COMMAND test_simulation_replay_selection)

add_executable(test_simulation_multi_chunk_guard tests/test_simulation_multi_chunk_guard.cpp)
target_link_libraries(test_simulation_multi_chunk_guard PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_multi_chunk_guard COMMAND test_simulation_multi_chunk_guard)

add_executable(test_simulation_multi_guard_differential tests/test_simulation_multi_guard_differential.cpp)
target_link_libraries(test_simulation_multi_guard_differential PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_multi_guard_differential COMMAND test_simulation_multi_guard_differential)

add_executable(test_simulation_guard_replay_format tests/test_simulation_guard_replay_format.cpp)
target_link_libraries(test_simulation_guard_replay_format PRIVATE phase17_replay_example)
add_test(NAME test_simulation_guard_replay_format COMMAND test_simulation_guard_replay_format)

add_executable(simulation_multi_guard_replay examples/simulation_multi_guard_replay.cpp)
target_link_libraries(simulation_multi_guard_replay PRIVATE phase17_replay_example)
add_test(NAME simulation_multi_guard_replay COMMAND simulation_multi_guard_replay)

add_executable(simulation_player_replay examples/simulation_player_replay.cpp)
target_link_libraries(simulation_player_replay PRIVATE phase17_replay_example)
add_test(NAME simulation_player_replay COMMAND simulation_player_replay)

add_executable(test_simulation_player_replay tests/test_simulation_player_replay.cpp)
target_link_libraries(test_simulation_player_replay PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_replay COMMAND test_simulation_player_replay)

add_executable(test_simulation_live_player tests/test_simulation_live_player.cpp)
target_link_libraries(test_simulation_live_player PRIVATE phase17_replay_example)
add_test(NAME test_simulation_live_player COMMAND test_simulation_live_player)

add_executable(test_simulation_player_obstacle tests/test_simulation_player_obstacle.cpp)
target_link_libraries(test_simulation_player_obstacle PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_obstacle COMMAND test_simulation_player_obstacle)

add_executable(test_simulation_player_obstacles tests/test_simulation_player_obstacles.cpp)
target_link_libraries(test_simulation_player_obstacles PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_obstacles COMMAND test_simulation_player_obstacles)

add_executable(test_simulation_player_goal tests/test_simulation_player_goal.cpp)
target_link_libraries(test_simulation_player_goal PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_goal COMMAND test_simulation_player_goal)

add_executable(test_simulation_player_course tests/test_simulation_player_course.cpp)
target_link_libraries(test_simulation_player_course PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_course COMMAND test_simulation_player_course)

add_executable(test_simulation_player_respawn tests/test_simulation_player_respawn.cpp)
target_link_libraries(test_simulation_player_respawn PRIVATE phase17_replay_example)
add_test(NAME test_simulation_player_respawn COMMAND test_simulation_player_respawn)

add_executable(simulation_player_scenario examples/simulation_player_scenario.cpp)
target_link_libraries(simulation_player_scenario PRIVATE phase17_replay_example)
add_test(NAME simulation_player_scenario COMMAND simulation_player_scenario)

add_executable(simulation_replay_scene_example examples/simulation_replay_scene.cpp)
target_link_libraries(simulation_replay_scene_example PRIVATE phase17_replay_example)
add_test(NAME simulation_replay_scene_example COMMAND simulation_replay_scene_example)

add_executable(test_simulation_world tests/test_simulation_world.cpp)
target_link_libraries(test_simulation_world PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_world COMMAND test_simulation_world)

add_executable(test_simulation_contacts tests/test_simulation_contacts.cpp)
target_link_libraries(test_simulation_contacts PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_contacts COMMAND test_simulation_contacts)

add_executable(test_simulation_static_box tests/test_simulation_static_box.cpp)
target_link_libraries(test_simulation_static_box PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_static_box COMMAND test_simulation_static_box)

add_executable(test_simulation_box_queries tests/test_simulation_box_queries.cpp)
target_link_libraries(test_simulation_box_queries PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_box_queries COMMAND test_simulation_box_queries)

add_executable(simulation_box_scene examples/simulation_box_scene.cpp)
target_link_libraries(simulation_box_scene PRIVATE phase17_simulation_world)
add_test(NAME simulation_box_scene COMMAND simulation_box_scene)

add_executable(test_simulation_pair_order tests/test_simulation_pair_order.cpp)
target_link_libraries(test_simulation_pair_order PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_pair_order COMMAND test_simulation_pair_order)

add_executable(test_simulation_chunks tests/test_simulation_chunks.cpp)
target_link_libraries(test_simulation_chunks PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_chunks COMMAND test_simulation_chunks)

add_executable(test_simulation_box_chunks tests/test_simulation_box_chunks.cpp)
target_link_libraries(test_simulation_box_chunks PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_box_chunks COMMAND test_simulation_box_chunks)

add_executable(simulation_box_streaming_scene examples/simulation_box_streaming_scene.cpp)
target_link_libraries(simulation_box_streaming_scene PRIVATE phase17_simulation_world)
add_test(NAME simulation_box_streaming_scene COMMAND simulation_box_streaming_scene)

add_executable(test_simulation_authored_area tests/test_simulation_authored_area.cpp)
target_link_libraries(test_simulation_authored_area PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_authored_area COMMAND test_simulation_authored_area)

add_executable(simulation_authored_area examples/simulation_authored_area.cpp)
target_link_libraries(simulation_authored_area PRIVATE phase17_simulation_world)
add_test(NAME simulation_authored_area COMMAND simulation_authored_area)

add_executable(test_simulation_open_world_slice tests/test_simulation_open_world_slice.cpp)
target_link_libraries(test_simulation_open_world_slice PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_open_world_slice COMMAND test_simulation_open_world_slice)

add_executable(simulation_open_world_slice examples/simulation_open_world_slice.cpp)
target_link_libraries(simulation_open_world_slice PRIVATE phase17_simulation_world)
add_test(NAME simulation_open_world_slice COMMAND simulation_open_world_slice)

add_executable(test_simulation_corridor_transition tests/test_simulation_corridor_transition.cpp)
target_link_libraries(test_simulation_corridor_transition PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_corridor_transition COMMAND test_simulation_corridor_transition)

add_executable(simulation_corridor_transition examples/simulation_corridor_transition.cpp)
target_link_libraries(simulation_corridor_transition PRIVATE phase17_simulation_world)
add_test(NAME simulation_corridor_transition COMMAND simulation_corridor_transition)

add_executable(test_simulation_area_controller tests/test_simulation_area_controller.cpp)
target_link_libraries(test_simulation_area_controller PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_area_controller COMMAND test_simulation_area_controller)

add_executable(simulation_area_controller_scene examples/simulation_area_controller_scene.cpp)
target_link_libraries(simulation_area_controller_scene PRIVATE phase17_simulation_world)
add_test(NAME simulation_area_controller_scene COMMAND simulation_area_controller_scene)

add_executable(test_simulation_chunk_replay tests/test_simulation_chunk_replay.cpp)
target_link_libraries(test_simulation_chunk_replay PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_chunk_replay COMMAND test_simulation_chunk_replay)

add_executable(test_simulation_chunk_boundary_replay tests/test_simulation_chunk_boundary_replay.cpp)
target_link_libraries(test_simulation_chunk_boundary_replay PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_chunk_boundary_replay COMMAND test_simulation_chunk_boundary_replay)

add_executable(test_simulation_chunk_guard tests/test_simulation_chunk_guard.cpp)
target_link_libraries(test_simulation_chunk_guard PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_chunk_guard COMMAND test_simulation_chunk_guard)

add_executable(test_simulation_guard_differential tests/test_simulation_guard_differential.cpp)
target_link_libraries(test_simulation_guard_differential PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_guard_differential COMMAND test_simulation_guard_differential)

add_executable(test_simulation_guarded_replay tests/test_simulation_guarded_replay.cpp)
target_link_libraries(test_simulation_guarded_replay PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_guarded_replay COMMAND test_simulation_guarded_replay)

add_executable(test_simulation_mass tests/test_simulation_mass.cpp)
target_link_libraries(test_simulation_mass PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_mass COMMAND test_simulation_mass)

add_executable(test_simulation_stability tests/test_simulation_stability.cpp)
target_link_libraries(test_simulation_stability PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_stability COMMAND test_simulation_stability)

add_executable(test_simulation_sleeping tests/test_simulation_sleeping.cpp)
target_link_libraries(test_simulation_sleeping PRIVATE phase17_replay_example)
add_test(NAME test_simulation_sleeping COMMAND test_simulation_sleeping)

add_executable(test_simulation_broadphase_differential tests/test_simulation_broadphase_differential.cpp)
target_link_libraries(test_simulation_broadphase_differential PRIVATE phase17_replay_example)
add_test(NAME test_simulation_broadphase_differential COMMAND test_simulation_broadphase_differential)

add_executable(test_simulation_floor_option tests/test_simulation_floor_option.cpp)
target_link_libraries(test_simulation_floor_option PRIVATE phase17_replay_example)
add_test(NAME test_simulation_floor_option COMMAND test_simulation_floor_option)

# Phase 23 Milestone M1: Blender-authored street segment (GLB reader is host-side, C++17 only).
add_library(street_asset STATIC examples/street_asset.cpp)
target_link_libraries(street_asset PUBLIC phase17_simulation_world)

# Phase 23 Milestone M1b: collision playground scene (host code over SimulationWorld, no OpenGL).
add_library(street_playground STATIC examples/street_playground.cpp)
target_link_libraries(street_playground PUBLIC street_asset)

# Phase 23 Milestone M4a: rotating-crate scene (host code over SimulationWorld, no OpenGL).
add_library(street_crate STATIC examples/street_crate.cpp)
target_link_libraries(street_crate PUBLIC street_asset)

# Milestone M5a: Unreal-independent crate bridge (unit, axis and orientation conversion; no Unreal headers).
add_library(crate_unreal_bridge STATIC examples/crate_unreal_bridge.cpp)
target_link_libraries(crate_unreal_bridge PUBLIC street_crate)

add_executable(test_street_segment tests/test_street_segment.cpp)
target_link_libraries(test_street_segment PRIVATE street_asset)
target_compile_definitions(test_street_segment PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_street_segment COMMAND test_street_segment)

add_executable(test_street_demo_camera tests/test_street_demo_camera.cpp)
target_include_directories(test_street_demo_camera PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_street_demo_camera COMMAND test_street_demo_camera)

add_executable(test_street_playground tests/test_street_playground.cpp)
target_link_libraries(test_street_playground PRIVATE street_playground)
target_compile_definitions(test_street_playground PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_street_playground COMMAND test_street_playground)

# Milestone M4a: dynamic cube bodies in the experimental world.
add_executable(test_simulation_dynamic_box tests/test_simulation_dynamic_box.cpp)
target_link_libraries(test_simulation_dynamic_box PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_dynamic_box COMMAND test_simulation_dynamic_box)
add_executable(test_simulation_sphere_crate_contact tests/test_simulation_sphere_crate_contact.cpp)
target_link_libraries(test_simulation_sphere_crate_contact PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_sphere_crate_contact COMMAND test_simulation_sphere_crate_contact)
add_executable(test_street_crate tests/test_street_crate.cpp)
target_link_libraries(test_street_crate PRIVATE street_crate)
target_compile_definitions(test_street_crate PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_street_crate COMMAND test_street_crate)
add_executable(test_crate_unreal_bridge tests/test_crate_unreal_bridge.cpp)
target_link_libraries(test_crate_unreal_bridge PRIVATE crate_unreal_bridge)
target_compile_definitions(test_crate_unreal_bridge PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_crate_unreal_bridge COMMAND test_crate_unreal_bridge)
add_executable(crate_unreal_reference examples/crate_unreal_reference.cpp)
target_link_libraries(crate_unreal_reference PRIVATE street_crate)
target_compile_definitions(crate_unreal_reference PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb"
    CRATE_UNREAL_REFERENCE_CSV="${CMAKE_CURRENT_BINARY_DIR}/crate_unreal_reference.csv")
add_test(NAME test_crate_unreal_reference COMMAND crate_unreal_reference)

# Phase 17 collision closure: helper parity and default-path golden results.
add_executable(test_simulation_collision_parity tests/test_simulation_collision_parity.cpp)
target_link_libraries(test_simulation_collision_parity PRIVATE phase17_simulation_world)
target_include_directories(test_simulation_collision_parity PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_simulation_collision_parity COMMAND test_simulation_collision_parity)

add_executable(test_simulation_collision_golden tests/test_simulation_collision_golden.cpp)
target_link_libraries(test_simulation_collision_golden PRIVATE street_asset)
target_compile_definitions(test_simulation_collision_golden PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_simulation_collision_golden COMMAND test_simulation_collision_golden)

add_executable(test_simulation_shared_collision_limits tests/test_simulation_shared_collision_limits.cpp)
target_link_libraries(test_simulation_shared_collision_limits PRIVATE phase17_simulation_world)
target_include_directories(test_simulation_shared_collision_limits PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_simulation_shared_collision_limits COMMAND test_simulation_shared_collision_limits)

add_executable(test_simulation_box_broadphase_differential tests/test_simulation_box_broadphase_differential.cpp)
target_link_libraries(test_simulation_box_broadphase_differential PRIVATE street_asset)
target_compile_definitions(test_simulation_box_broadphase_differential PRIVATE
    STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
add_test(NAME test_simulation_box_broadphase_differential COMMAND test_simulation_box_broadphase_differential)

add_executable(test_simulation_removal_during_iteration tests/test_simulation_removal_during_iteration.cpp)
target_link_libraries(test_simulation_removal_during_iteration PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_removal_during_iteration COMMAND test_simulation_removal_during_iteration)

add_executable(test_simulation_force tests/test_simulation_force.cpp)
target_link_libraries(test_simulation_force PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_force COMMAND test_simulation_force)

add_executable(test_simulation_restitution tests/test_simulation_restitution.cpp)
target_link_libraries(test_simulation_restitution PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_restitution COMMAND test_simulation_restitution)

add_executable(test_simulation_bounce_threshold tests/test_simulation_bounce_threshold.cpp)
target_link_libraries(test_simulation_bounce_threshold PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_bounce_threshold COMMAND test_simulation_bounce_threshold)

add_executable(test_simulation_segment tests/test_simulation_segment.cpp)
target_link_libraries(test_simulation_segment PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_segment COMMAND test_simulation_segment)

add_executable(test_simulation_floor_query tests/test_simulation_floor_query.cpp)
target_link_libraries(test_simulation_floor_query PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_floor_query COMMAND test_simulation_floor_query)

add_executable(test_simulation_scene_segment tests/test_simulation_scene_segment.cpp)
target_link_libraries(test_simulation_scene_segment PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_scene_segment COMMAND test_simulation_scene_segment)

add_executable(test_simulation_overlap_filter tests/test_simulation_overlap_filter.cpp)
target_link_libraries(test_simulation_overlap_filter PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_overlap_filter COMMAND test_simulation_overlap_filter)

add_executable(test_simulation_overlap_pairs tests/test_simulation_overlap_pairs.cpp)
target_link_libraries(test_simulation_overlap_pairs PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_overlap_pairs COMMAND test_simulation_overlap_pairs)

add_executable(test_simulation_pair_lifecycle tests/test_simulation_pair_lifecycle.cpp)
target_link_libraries(test_simulation_pair_lifecycle PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_pair_lifecycle COMMAND test_simulation_pair_lifecycle)

add_executable(test_simulation_replay tests/test_simulation_replay.cpp)
target_link_libraries(test_simulation_replay PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_replay COMMAND test_simulation_replay)

add_executable(test_simulation_replay_recovery tests/test_simulation_replay_recovery.cpp)
target_link_libraries(test_simulation_replay_recovery PRIVATE phase17_simulation_world)
add_test(NAME test_simulation_replay_recovery COMMAND test_simulation_replay_recovery)

add_executable(simulation_world_example examples/simulation_world.cpp)
target_link_libraries(simulation_world_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_world_example COMMAND simulation_world_example)

add_executable(simulation_world_benchmark examples/simulation_world_benchmark.cpp)
target_link_libraries(simulation_world_benchmark PRIVATE phase17_simulation_world)
# Correctness smoke test only: a small step count; timing is never a pass/fail gate.
add_test(NAME simulation_world_benchmark_smoke COMMAND simulation_world_benchmark --steps 20 --repeats 1)

add_executable(simulation_scene_example examples/simulation_scene.cpp)
target_link_libraries(simulation_scene_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_scene_example COMMAND simulation_scene_example)

add_executable(simulation_streaming_scene_example examples/simulation_streaming_scene.cpp)
target_link_libraries(simulation_streaming_scene_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_streaming_scene_example COMMAND simulation_streaming_scene_example)

add_executable(simulation_chunk_boundary_example examples/simulation_chunk_boundary.cpp)
target_link_libraries(simulation_chunk_boundary_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_chunk_boundary_example COMMAND simulation_chunk_boundary_example)

add_executable(simulation_guarded_streaming_example examples/simulation_guarded_streaming.cpp)
target_link_libraries(simulation_guarded_streaming_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_guarded_streaming_example COMMAND simulation_guarded_streaming_example)

add_executable(simulation_3d_scene_example examples/simulation_3d_scene.cpp)
target_link_libraries(simulation_3d_scene_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_3d_scene_example COMMAND simulation_3d_scene_example)

add_executable(simulation_bounce_scene_example examples/simulation_bounce_scene.cpp)
target_link_libraries(simulation_bounce_scene_example PRIVATE phase17_simulation_world)
add_test(NAME simulation_bounce_scene_example COMMAND simulation_bounce_scene_example)

add_executable(simulation_console_demo examples/simulation_console_demo.cpp)
target_link_libraries(simulation_console_demo PRIVATE phase17_simulation_world)
add_test(NAME simulation_console_demo COMMAND simulation_console_demo)

if(WIN32)
    add_executable(simulation_window_demo WIN32 examples/simulation_window_demo.cpp)
    target_link_libraries(simulation_window_demo PRIVATE phase17_simulation_world user32 gdi32)
    add_executable(simulation_3d_window_demo WIN32 examples/simulation_3d_window.cpp)
    target_link_libraries(simulation_3d_window_demo PRIVATE phase17_simulation_world user32 gdi32 opengl32)
    add_executable(simulation_live_player WIN32 examples/simulation_live_player.cpp)
    target_link_libraries(simulation_live_player PRIVATE phase17_replay_example user32 gdi32 opengl32 shell32)
    add_executable(simulation_replay_viewer WIN32 examples/simulation_replay_viewer.cpp)
    target_link_libraries(simulation_replay_viewer PRIVATE phase17_replay_example user32 gdi32 opengl32 shell32)
    add_executable(street_demo WIN32 examples/street_demo.cpp)
    target_link_libraries(street_demo PRIVATE street_playground street_crate user32 gdi32 opengl32)
    target_compile_definitions(street_demo PRIVATE
        STREET_SEGMENT_GLB_PATH="${CMAKE_CURRENT_SOURCE_DIR}/assets/street/street_segment.glb")
endif()

add_executable(test_engine_integration tests/test_engine_integration.cpp)
target_link_libraries(test_engine_integration PRIVATE PhysicsEngine)
target_include_directories(test_engine_integration PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME test_engine_integration COMMAND test_engine_integration)

add_executable(test_em_exports tests/test_em_exports.cpp)
target_link_libraries(test_em_exports PRIVATE PhysicsEngine)
target_include_directories(test_em_exports PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_em_exports COMMAND test_em_exports)

add_executable(test_quantum_exports tests/test_quantum_exports.cpp)
target_link_libraries(test_quantum_exports PRIVATE PhysicsEngine)
target_include_directories(test_quantum_exports PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_quantum_exports COMMAND test_quantum_exports)

add_executable(test_classical_exports tests/test_classical_exports.cpp)
target_link_libraries(test_classical_exports PRIVATE PhysicsEngine)
target_include_directories(test_classical_exports PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_classical_exports COMMAND test_classical_exports)

add_executable(test_nuclear_exports tests/test_nuclear_exports.cpp)
target_link_libraries(test_nuclear_exports PRIVATE PhysicsEngine)
target_include_directories(test_nuclear_exports PRIVATE ${CMAKE_CURRENT_SOURCE_DIR})
add_test(NAME test_nuclear_exports COMMAND test_nuclear_exports)

add_executable(test_fluid_api tests/test_fluid_api.cpp)
target_link_libraries(test_fluid_api PRIVATE PhysicsEngine)
target_include_directories(test_fluid_api PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
    ${FLUID_DIR}
)
add_test(NAME test_fluid_api COMMAND test_fluid_api)

add_executable(test_engine_metadata tests/test_engine_metadata.cpp)
target_link_libraries(test_engine_metadata PRIVATE PhysicsEngine)
target_include_directories(test_engine_metadata PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME test_engine_metadata COMMAND test_engine_metadata)

add_executable(test_async_stress tests/test_async_stress.cpp)
target_link_libraries(test_async_stress PRIVATE PhysicsEngine)
target_include_directories(test_async_stress PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME test_async_stress COMMAND test_async_stress)

add_executable(test_coupling_science tests/test_coupling_science.cpp)
target_link_libraries(test_coupling_science PRIVATE PhysicsEngine)
target_include_directories(test_coupling_science PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}
)
add_test(NAME test_coupling_science COMMAND test_coupling_science)

# ── OBB collision test ───────────────────────────────────────────────────────
add_executable(test_obb tests/test_obb.cpp)
target_include_directories(test_obb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_obb COMMAND test_obb)

# ── Sphere collision test ────────────────────────────────────────────────────
add_executable(test_sphere tests/test_sphere.cpp)
target_include_directories(test_sphere PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_sphere COMMAND test_sphere)
add_executable(test_sphere_robust tests/test_sphere_robust.cpp)
target_include_directories(test_sphere_robust PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_sphere_robust COMMAND test_sphere_robust)
# ── Narrowphase collision test ───────────────────────────────────────────────
add_executable(test_narrowphase tests/test_narrowphase.cpp)
target_include_directories(test_narrowphase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_narrowphase COMMAND test_narrowphase)
# ── Broadphase collision test ────────────────────────────────────────────────
add_executable(test_broadphase tests/test_broadphase.cpp)
target_include_directories(test_broadphase PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_broadphase COMMAND test_broadphase)
# ── Triangle collision test ──────────────────────────────────────────────────
add_executable(test_triangle tests/test_triangle.cpp)
target_include_directories(test_triangle PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_triangle COMMAND test_triangle)
# ── Plane collision test ─────────────────────────────────────────────────────
add_executable(test_plane tests/test_plane.cpp)
target_include_directories(test_plane PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_plane COMMAND test_plane)

# ── Ray intersection test ────────────────────────────────────────────────────
add_executable(test_ray tests/test_ray.cpp)
target_include_directories(test_ray PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_ray COMMAND test_ray)
# ── Capsule collision test ───────────────────────────────────────────────────
add_executable(test_capsule tests/test_capsule.cpp)
target_include_directories(test_capsule PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_capsule COMMAND test_capsule)
# ── AABB collision test ─────────────────────────────────────────────────────
add_executable(test_aabb tests/test_aabb.cpp)
target_include_directories(test_aabb PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_aabb COMMAND test_aabb)
# ── Convex Polyhedron collision test ─────────────────────────────────────────
add_executable(test_convex_polyhedron tests/test_convex_polyhedron.cpp)
target_include_directories(test_convex_polyhedron PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_convex_polyhedron COMMAND test_convex_polyhedron)

# ── Collision edge-case test ─────────────────────────────────────────────────
add_executable(test_collision_edges tests/test_collision_edges.cpp)
target_include_directories(test_collision_edges PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/include)
add_test(NAME test_collision_edges COMMAND test_collision_edges)
