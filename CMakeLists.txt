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
    src/world/gen/UtilityProps.cpp
    src/world/gen/UtilityComplexGen.cpp
    src/world/gen/SewerProps.cpp
    src/world/gen/SewerBiomeGen.cpp
    src/game/Player.cpp
    src/game/GameWorld.cpp
    src/game/WorldStreaming.cpp
    src/game/RobotAI.cpp
    src/game/RatEcology.cpp
    src/game/RatKinematics.cpp
    src/game/WorldInteraction.cpp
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
)
target_compile_options(mega PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})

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
        tests/ModelAndAnimTests.cpp
        $<TARGET_OBJECTS:mega_sim>
    )
    target_include_directories(mega_tests PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/src)
    target_link_libraries(mega_tests PRIVATE GTest::gtest_main SDL3::SDL3)
    target_compile_options(mega_tests PRIVATE ${MEGA_WARN_AND_OPT_FLAGS})
    include(GoogleTest)
    gtest_discover_tests(mega_tests)
endif()
