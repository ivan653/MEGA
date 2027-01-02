cmake_minimum_required(VERSION 3.20)
project(MEGA VERSION 0.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

find_package(SDL3 REQUIRED)
find_package(OpenGL REQUIRED)
find_package(PkgConfig REQUIRED)
pkg_check_modules(EPOXY REQUIRED IMPORTED_TARGET epoxy)
pkg_check_modules(PNG REQUIRED IMPORTED_TARGET libpng)

set(MEGA_WARN_AND_OPT_FLAGS
    -Wall -Wextra -Wpedantic
    $<$<CONFIG:Release>:-O3>
    $<$<CONFIG:Debug>:-g -O0>
)

# OpenGL-isolated CPU simulation object library (compiled once, shared by mega & mega_tests)
add_library(mega_sim OBJECT
    src/core/ObjLoader.cpp
    src/core/MeshValidator.cpp
    src/world/WorldGrid.cpp
    src/world/LightBaker.cpp
    src/world/gen/MegaGenerator.cpp
    src/world/gen/TileSetConfig.cpp
    src/world/gen/BiomeFlowGraph.cpp
    src/world/gen/ModularTileGenerator.cpp
    src/world/gen/UtilityProps.cpp
    src/world/gen/UtilityRooms.cpp
    src/world/gen/UtilityMacroPlan.cpp
    src/world/gen/UtilityComplexGen.cpp
    src/world/gen/SewerProps.cpp
    src/world/gen/SewerBiomeGen.cpp
    src/world/gen/DowntownProps.cpp
    src/world/gen/DowntownInteriors.cpp
    src/world/gen/DowntownResidential.cpp
    src/world/gen/DowntownGen.cpp
    src/world/gen/DowntownTileSet.cpp
    src/world/gen/UtilityTileSet.cpp
    src/game/Player.cpp
    src/game/GameWorld.cpp
    src/game/WorldStreaming.cpp
    src/game/RobotAI.cpp
    src/game/RatEcology.cpp
    src/game/RatKinematics.cpp
    src/game/SaberStag.cpp
    src/game/SaberStagKinematics.cpp
    src/game/RatStalker.cpp
    src/game/WorldInteraction.cpp
    src/game/PipeHazards.cpp
    src/game/BackpackAndCrafting.cpp
    src/game/HeldItemsAndCombat.cpp
    src/game/PlayerAnimation.cpp
    src/game/WorldRenderGather.cpp
    src/game/Inventory3D.cpp
    src/game/LockpickMinigame.cpp
    src/game/MossMinigame.cpp
    src/audio/AudioEngine.cpp
)

target_include_directories(mega_sim PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(mega_sim PRIVATE SDL3::SDL3)
target_compile_options(mega_sim PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})

add_executable(mega
    src/main.cpp
    src/render/Shader.cpp
    src/render/Framebuffer.cpp
    src/render/TextureAtlas.cpp
    src/render/WorldMesher.cpp
    src/render/BillboardRenderer.cpp
    src/render/RobotRenderer.cpp
    src/render/ModelRenderer.cpp
    src/render/HudRenderer.cpp
    $<TARGET_OBJECTS:mega_sim>
)

target_include_directories(mega PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(mega PRIVATE
    SDL3::SDL3
    OpenGL::GL
    PkgConfig::EPOXY
    PkgConfig::PNG
)
target_compile_options(mega PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})

# Dear ImGui static library (editor-only, kept isolated from mega & mega_tests)
add_library(imgui_editor STATIC
    third_party/imgui/imgui.cpp
    third_party/imgui/imgui_draw.cpp
    third_party/imgui/imgui_tables.cpp
    third_party/imgui/imgui_widgets.cpp
    third_party/imgui/backends/imgui_impl_sdl3.cpp
    third_party/imgui/backends/imgui_impl_opengl3.cpp
)
target_include_directories(imgui_editor PUBLIC
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui
    ${CMAKE_CURRENT_SOURCE_DIR}/third_party/imgui/backends
)
target_link_libraries(imgui_editor PUBLIC SDL3::SDL3 OpenGL::GL)

# Headless Editor Business Logic (NO ImGui, NO OpenGL — unit-tested in mega_tests!)
add_library(mega_editor_core OBJECT
    src/editor/core/EditorCommand.cpp
    src/editor/core/SelectionModel.cpp
    src/editor/core/ViewportCamera.cpp
    src/editor/core/GizmoMath.cpp
    src/editor/core/AssetDatabase.cpp
    src/editor/core/TileValidator.cpp
    src/editor/core/RoomBrushTool.cpp
    src/editor/core/RoomAuthoringOps.cpp
    src/editor/core/GameSyncService.cpp
)
target_include_directories(mega_editor_core PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(mega_editor_core PRIVATE SDL3::SDL3)
target_compile_options(mega_editor_core PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})

# Standalone Code-First World Generation Engine & Visual Editor
add_executable(mega_editor
    src/editor/editor_main.cpp
    src/editor/EditorApp.cpp
    src/editor/EditorTheme.cpp
    src/editor/EditorPanels.cpp
    src/editor/Preview2DView.cpp
    src/editor/Preview3DView.cpp
    src/editor/render/ViewportFbo.cpp
    src/editor/render/DebugDraw3D.cpp
    src/editor/render/ThumbnailRenderer.cpp
    src/editor/panels/OutlinerPanel.cpp
    src/editor/panels/PlacePalettePanel.cpp
    src/editor/panels/InspectorPanel.cpp
    src/editor/panels/AssetBrowserPanel.cpp
    src/editor/panels/DiagnosticsPanel.cpp
    src/editor/panels/ConsolePanel.cpp
    src/editor/panels/CommandPalette.cpp
    src/editor/panels/FlowGraphPanel.cpp
    src/editor/viewports/TileViewport.cpp
    src/render/Shader.cpp
    src/render/TextureAtlas.cpp
    src/render/WorldMesher.cpp
    $<TARGET_OBJECTS:mega_sim>
    $<TARGET_OBJECTS:mega_editor_core>
)
target_include_directories(mega_editor PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
target_link_libraries(mega_editor PRIVATE
    imgui_editor
    SDL3::SDL3
    OpenGL::GL
    PkgConfig::EPOXY
)
target_compile_options(mega_editor PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})

# Optional GoogleTest for generator, physics, AI, inventory & model unit tests
find_package(GTest QUIET)
if(GTest_FOUND)
    enable_testing()
    add_executable(mega_tests
        tests/PhysicsAndWorldGenTests.cpp
        tests/InteractionAndMinigameTests.cpp
        tests/InventoryAndCraftingTests.cpp
        tests/RobotTests.cpp
        tests/RatEcologyTests.cpp
        tests/SaberStagTests.cpp
        tests/UtilityGameplayTests.cpp
        tests/ModelAndAnimTests.cpp
        tests/DowntownTests.cpp
        tests/WorldGenEditorTests.cpp
        tests/EditorCoreTests.cpp
        $<TARGET_OBJECTS:mega_sim>
        $<TARGET_OBJECTS:mega_editor_core>
    )
    target_include_directories(mega_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mega_tests PRIVATE GTest::gtest_main SDL3::SDL3)
    target_compile_options(mega_tests PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})
    include(GoogleTest)
    gtest_discover_tests(mega_tests)
endif()
