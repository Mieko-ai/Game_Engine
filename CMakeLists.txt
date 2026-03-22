cmake_minimum_required(VERSION 3.16)
project(Game_Engine)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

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
target_link_libraries(imgui PUBLIC
        glfw
        glad
        magic_enum
)

# -------- FFmpeg --------
set(FFMPEG_DIR "${CMAKE_SOURCE_DIR}/lib/ffmpeg")
add_library(ffmpeg INTERFACE)
target_include_directories(ffmpeg INTERFACE
        ${FFMPEG_DIR}/include
)
target_link_libraries(ffmpeg INTERFACE
        ${FFMPEG_DIR}/lib/avcodec.lib
        ${FFMPEG_DIR}/lib/avformat.lib
        ${FFMPEG_DIR}/lib/avutil.lib
        ${FFMPEG_DIR}/lib/swscale.lib
        ${FFMPEG_DIR}/lib/swresample.lib
)

# -------- miniaudio (header only) --------
add_library(miniaudio INTERFACE)
target_include_directories(miniaudio INTERFACE
        lib/miniaudio
)

# =========================================================
# Engine (Library)
# =========================================================
add_library(GameEngine
        # Core
        Engine/src/core/GameLoop.cpp
        Engine/src/core/GameEngine.cpp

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

        # Video
     #   Engine/src/Resources/VideoPlayer.cpp
)

target_include_directories(GameEngine PUBLIC
        Engine/include
        Engine/src
)

target_link_libraries(GameEngine PUBLIC
        glm
        glfw
        glad
        imgui
        stb
        magic_enum
        ffmpeg
        miniaudio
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

# ===== Assets kopieren =====
add_custom_command(TARGET Game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:Game>/assets"
        COMMENT "Copying assets"
)

# ===== FFmpeg DLLs kopieren =====
add_custom_command(TARGET Game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${FFMPEG_DIR}/bin"
        "$<TARGET_FILE_DIR:Game>"
        COMMENT "Copying FFmpeg DLLs"
)