cmake_minimum_required(VERSION 3.16)
project(Game_Engine)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# =========================================================
# Third Party
# =========================================================

# -------- GLAD --------
add_library(glad
        lib/glad/src/glad.c
)
target_include_directories(glad PUBLIC
        lib/glad/include
)

# -------- GLM (header only) --------
add_library(glm INTERFACE)
target_include_directories(glm INTERFACE
        lib/glm
)

# -------- GLFW --------
add_subdirectory(lib/glfw)

# -------- stb --------
add_library(stb
        lib/stb/stb_image_impl.cpp
)
target_include_directories(stb PUBLIC
        lib/stb
)

# -------- magic_enum (header only) --------
add_library(magic_enum INTERFACE)
target_include_directories(magic_enum INTERFACE
        lib/magic_enum
)

# -------- libvpx (VP8/VP9 Video Codec) --------
set(LIBVPX_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/lib/libvpx/include")
set(LIBVPX_LIB_DIR "${CMAKE_SOURCE_DIR}/lib/libvpx/lib")
set(LIBVPX_BIN_DIR "${CMAKE_SOURCE_DIR}/lib/libvpx/bin")

# Finde die vpx library
find_library(VPX_LIBRARY NAMES vpx PATHS ${LIBVPX_LIB_DIR} NO_DEFAULT_PATH REQUIRED)

add_library(libvpx INTERFACE)
target_include_directories(libvpx INTERFACE ${LIBVPX_INCLUDE_DIR})
target_link_libraries(libvpx INTERFACE ${VPX_LIBRARY})

# -------- ImGui --------
set(IMGUI_DIR lib/ImGUI/imgui-master)

add_library(imgui
        ${IMGUI_DIR}/imgui.cpp
        ${IMGUI_DIR}/imgui_draw.cpp
        ${IMGUI_DIR}/imgui_tables.cpp
        ${IMGUI_DIR}/imgui_widgets.cpp
        ${IMGUI_DIR}/imgui_demo.cpp
        ${IMGUI_DIR}/backends/imgui_impl_glfw.cpp
        ${IMGUI_DIR}/backends/imgui_impl_opengl3.cpp
)

target_include_directories(imgui PUBLIC
        ${IMGUI_DIR}
        ${IMGUI_DIR}/backends
)

target_link_libraries(imgui
        glfw
        glad
        magic_enum
)

# =========================================================
# Engine (Library)
# =========================================================
add_library(GameEngine
        # Core
        Engine/src/core/GameLoop.cpp

        # ECS
        Engine/src/Resources/CreateEntity.cpp
        Engine/src/Ecs/EcsDatenbank.cpp
        Engine/src/Ecs/EntityLoader.cpp
        Engine/src/Ecs/EntityManager.cpp

        # Render
        Engine/src/Render/Shader.cpp
        Engine/src/Render/Window.cpp

        # Resources
        Engine/src/Resources/ImGUIManager.cpp
        Engine/src/Resources/InputManager.cpp
        Engine/src/Resources/MeshLibrary.cpp
        Engine/src/Resources/ShaderLibary.cpp
        Engine/src/Resources/TextureManager.cpp
        Engine/include/Resources/EntityRessourceLoader/ResourceLoader.cpp
        Engine/include/Resources/EntityRessourceLoader/Utility.cpp
        Engine/include/Resources/EntityRessourceLoader/Parsers.cpp

        # World
        Engine/src/world/Chunk.cpp
        Engine/src/world/WorldBase.cpp

        # GameEngine
        Engine/src/core/GameEngine.cpp
        Engine/src/Ecs/TransformSparseSet.h
        Engine/include/core/utilities.h

        # Video
        lib/video/CutscenePlayer.cpp
        Engine/include/Resources/EntityRessourceLoader/RessourceDebugger.h
)

target_include_directories(GameEngine
        PUBLIC
        Engine/include
        Engine/src
        lib/video
)

target_link_libraries(GameEngine
        PUBLIC
        glm
        glfw
        glad
        imgui
        stb
        libvpx
        magic_enum
        opengl32
)

# =========================================================
# Game (Executable)
# =========================================================

add_executable(Game
        Game/Abilities.cpp
        Game/New2DTextWorld.cpp
        Game/Player.cpp
        Game/GrapplingHook.cpp
        Game/Game.cpp
)

target_link_libraries(Game
        GameEngine
)

# ===== Copy Assets =====
add_custom_command(TARGET Game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:Game>/assets"
        COMMENT "Copying assets"
)

# ===== Copy libvpx DLLs =====
if(EXISTS ${LIBVPX_BIN_DIR})
    add_custom_command(TARGET Game POST_BUILD
            COMMAND ${CMAKE_COMMAND} -E copy_directory
            "${LIBVPX_BIN_DIR}"
            "$<TARGET_FILE_DIR:Game>"
            COMMENT "Copying libvpx DLLs"
    )
else()
    message(WARNING "libvpx bin directory not found: ${LIBVPX_BIN_DIR}")
endif()