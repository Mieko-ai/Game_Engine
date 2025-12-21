

cmake_minimum_required(VERSION 3.10)
project(Game_Enviroment)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# ----------------------------
# GLAD
# ----------------------------
include_directories(${CMAKE_SOURCE_DIR}/lib/glad/include)
add_library(glad ${CMAKE_SOURCE_DIR}/lib/glad/src/glad.c)

# ----------------------------
# GLM (header-only)
# ----------------------------
include_directories(${CMAKE_SOURCE_DIR}/lib/glm)


# ----------------------------
# GLFW
# ----------------------------
add_subdirectory(lib/glfw)
include_directories(lib/glfw/include)

# ----------------------------
# stb_image (Header only)
# ----------------------------
include_directories(${CMAKE_SOURCE_DIR}/lib/stb)

# ----------------------------
# Engine & Game Includes
# ----------------------------
include_directories(${CMAKE_SOURCE_DIR}/include)

#Magic enum
include_directories(${CMAKE_SOURCE_DIR}/lib/magic_enum)

# ----------------------------
# Quellcode-Dateien sammeln
# ----------------------------
file(GLOB_RECURSE ENGINE_SOURCES
${CMAKE_SOURCE_DIR}/src/core/*.cpp
${CMAKE_SOURCE_DIR}/src/Input/*.cpp
${CMAKE_SOURCE_DIR}/src/Game.cpp
)

file(GLOB_RECURSE ENGINE_HEADERS
${CMAKE_SOURCE_DIR}/include/core/*.h
${CMAKE_SOURCE_DIR}/include/Input/*.h
${CMAKE_SOURCE_DIR}/include/Game.h
)



# ----------------------------
# Executable
# ----------------------------
add_executable(Game_Enviroment
main.cpp
${ENGINE_SOURCES}
${ENGINE_HEADERS}
src/core/Window.cpp
include/core/Window.h
include/ecs/Components.h
include/world/Chunk.h
src/world/Chunk.cpp
include/world/WorldBase.h
src/world/WorldBase.cpp
"src/Resource Manager/MeshLibary.cpp"
        "src/Resource Manager/EntityManager.cpp"
        "include/Resource Manager/MeshLibrary.h"
        include/ecs/SparseSet.h
        trash/SheredPool.h
        src/ecs/Ecs_Datenbank.cpp
        include/ecs/Ecs_Datenbank.h
        src/world/Overworld.cpp
        include/world/Overworld.h
        include/core/Camera.h
        src/core/Gameloop.cpp
        include/core/Gameloop.h
        "include/core/StyleParser.h"
        "src/Resource Manager/CreateEntity.cpp"
        "include/Resource Manager/CreateEntity.h"
        include/world/PhysicsStep.h
        "include/core/Loaderloop.h"
        include/core/ThreadSafeQueue.h
        "src/Resource Manager/TextureManager.cpp"
        "include/Resource Manager/TextureManager.h"
        src/core/stb_image_impl.cpp
        "src/Resource Manager/createAnimationStyle.cpp"
        "include/Resource Manager/createAnimationStyle.h"
        "src/Resource Manager/createScaleStyle.cpp"
        "src/Resource Manager/createScaleStyle.h"
        src/ecs/Entity_Loader.cpp
        include/ecs/Entity_Loader.h
        "include/Resource Manager/InputManager.cpp"
        "include/Resource Manager/InputManager.h"
        include/world/New2DTextWorld.cpp
        include/world/New2DTextWorld.h
        "src/Resource Manager/ShaderLibary.cpp"
        "include/Resource Manager/ShaderLibary.h"
        include/core/Collider.h
        Mods/player.cpp
        Mods/player.h
        Mods/grabblingHook.cpp
        Mods/grabblingHook.h
        Mods/abilities.cpp
        Mods/abilities.h
        include/core/CollisionStep.h
        include/ecs/Systems/PhysiksSystem.h
        "include/Resource Manager/EntityLoadType.h"
        include/ecs/Systems/TrackingSystem.h


)

# ----------------------------
# Link Libraries
# ----------------------------
target_link_libraries(Game_Enviroment
glad
glfw
opengl32 # Für Windows
)
