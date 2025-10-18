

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
src/ecs/MeshLibary.cpp
src/ecs/EntityManager.cpp
include/ecs/MeshLibrary.h
include/ecs/SparseSet.h
include/ecs/SheredPool.h
        src/ecs/World_Entities.cpp
        include/ecs/World_Entities.h
        src/world/Overworld.cpp
        include/world/Overworld.h
        include/ecs/Camera.h
        src/core/Gameloop.cpp
        include/core/Gameloop.h
        include/boxen/StyleParser.h
        src/boxen/CreateEntity.cpp
        include/boxen/CreateEntity.h
        include/core/PhysicsStep.h
        include/ecs/Entity_Loader.h
        include/core/ThreadSafeQueue.h


)

# ----------------------------
# Link Libraries
# ----------------------------
target_link_libraries(Game_Enviroment
glad
glfw
opengl32 # Für Windows
)
