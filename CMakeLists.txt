cmake_minimum_required(VERSION 3.16)
project(Game_Engine)


set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Laufzeit-Entwicklungswerkzeuge sind unabhängig vom Spiel-Build abschaltbar.
# Für einen schlanken Build beide Optionen auf OFF setzen.
option(GAME_DEV_TOOLS "ImGui-basierte Entwicklungswerkzeuge mitbauen" ON)
option(GAME_DEV_LOD_COLORS "Optionale Chunk-LOD-Farbvisualisierung mitbauen" ON)

# Schnellere Builds: mehrere .cpp werden zu einer Translation Unit zusammengefasst
set(CMAKE_UNITY_BUILD ON)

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

# -------- miniaudio --------
# Kompiliert die Implementierung genau einmal in einer eigenen TU
add_library(miniaudio STATIC
        lib/audio/miniaudio_impl.cpp
        Engine_/resources/Audio/audio.h
)
target_include_directories(miniaudio PUBLIC
        lib/audio
)

#----------fastnoise--------------
add_library(fastNoise STATIC
        lib/fastNoiseLight/FastNoise_impl.cpp
)
target_include_directories(fastNoise PUBLIC
        lib/fastNoiseLight
)


# -------- ImGui: nur im Entwicklungs-Build --------
if (GAME_DEV_TOOLS)
    set(IMGUI_DIR lib/ImGUI/imgui-master)

    add_library(imgui STATIC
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

    # ImGui hat einen eigenen internen OpenGL-Loader der mit glad im Unity-Build kollidiert
    set_target_properties(imgui PROPERTIES UNITY_BUILD OFF)
endif ()

# -------- FFmpeg --------
set(FFMPEG_DIR "${CMAKE_SOURCE_DIR}/lib/ffmpeg")
add_library(ffmpeg INTERFACE
        lib/fastNoiseLight/FastNoiseLite.h)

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


# -------- Flecs --------
add_library(flecs STATIC
        lib/flecs/flecs.c
)

target_include_directories(flecs PUBLIC
        lib/flecs
)

target_link_libraries(flecs PUBLIC
        ws2_32
        dbghelp
)

# =========================================================
# Engine (Library)
# =========================================================
add_library(GameEngine
        # Core
        Engine_/core/GameLoop.cpp
        Engine_/core/Engine_Game.cpp

        # Loading (Reihenfolge = Ladekette, siehe Engine_/loading/README.md)
        Engine_/loading/CreateEntity.cpp      # Einstieg fuer Spielcode
        Engine_/loading/EntityLoader.cpp      # Thread-Bruecke prepare/commit
        Engine_/loading/AssetLoader.cpp       # Datei -> Ladeergebnis
        Engine_/loading/ComponentRegistry.cpp # JSON-Key <-> Component
        Engine_/loading/ComponentBindings.cpp # hier neue Components eintragen
        Engine_/loading/ValueParsers.cpp
        Engine_/loading/ValueReader.cpp

        # Render
        Engine_/render/Shader.cpp
        Engine_/render/Window.cpp

        # Resources
        Engine_/resources/InputManager.cpp
        Engine_/resources/MeshLibary/MeshLibrary.cpp
        Engine_/resources/MeshLibary/ModelLibrary.cpp
        Engine_/resources/MeshLibary/GltfModelImporter.cpp
        Engine_/resources/ShaderLibary/ShaderLibary.cpp
        Engine_/resources/TexturLibary/TextureManager.cpp

        # Audio
        Engine_/resources/Audio/audio.cpp

        # Video
        Engine_/resources/Video/VideoPlayer.cpp


        # World
        Engine_/world/Chunk.cpp
        Engine_/world/ChunkMesher.cpp
        Engine_/world/ChunkManager.cpp
        #   Engine/src/world/WorldBase_old.cpp
        #    Engine/src/world/WorldBase.cpp
        Engine_/resources/ShaderLibary/LightShader.cpp
        Engine_/resources/ShaderLibary/LightShader.h

        Engine_/core/ME_Plugin.h
        Engine_/Game-Engine.h
        Engine_/ecs/ecs_rendersnapshot.cpp
        Engine_/ecs/ecs_rendersnapshot.h
        Engine_/ecs/ecs_animation.cpp
        Engine_/ecs/ecs_animation.h
        Engine_/render/render_drawEntities.cpp
        Engine_/render/render_drawEntities.h
        Engine_/render/RegionMeshStore.cpp
        Engine_/render/RegionMeshStore.h
        Engine_/render/DrawStats.h
        Engine_/render/FogParams.h
        Engine_/render/ReverseZ.h
        Engine_/render/Skybox.cpp
        Engine_/render/Skybox.h
        Engine_/render/SkyboxSource.h
        Engine_/world/WorldBase.cpp
        Engine_/world/WorldBase.h
        Engine_/world/TerrainWorld.cpp
        Engine_/world/TerrainWorld.h
        Engine_/ecs/ecs_gravity.cpp
        Engine_/ecs/ecs_gravity.h
        Engine_/render/renderSnapshot.h
        Engine_/ecs/PlayerEventSystem.h
        Engine_/world/BlockLib.cpp
        Engine_/world/BlockLib.h
        Engine_/world/EditStore.cpp
        Engine_/world/EditStore.h
        Engine_/ecs/ecs_movement.cpp
        Engine_/ecs/ecs_movement.h
        Engine_/ecs/ecs_collisionSystem.cpp
        Engine_/ecs/ecs_collisionSystem.h
        Engine_/ecs/ecs_solid_collision.cpp
        Engine_/ecs/ecs_solid_collision.h
        Engine_/ecs/CollisionTags.h
        Engine_/resources/MeshLibary/MeshGenerator.cpp
        Engine_/resources/MeshLibary/MeshGenerator.h
        Engine_/resources/MeshLibary/ChunkMeshLibrary.cpp
        Engine_/resources/MeshLibary/ChunkMeshLibrary.h
        Engine_/resources/MeshLibary/GpuBufferUtils.h
        Engine_/resources/MeshLibary/TwoBoneIK.h
        Engine_/world/Block_Data.cpp
        Engine_/world/Block_Data.h
        Game/Worlds/testWorlds/LoadingScreen.cpp
        Game/Worlds/testWorlds/LoadingScreen.h
        Engine_/core/FrameLimiter.h
)

target_include_directories(GameEngine
        PUBLIC
        Engine_
)

if (GAME_DEV_TOOLS)
    target_sources(GameEngine PRIVATE Engine_/resources/ImGUIManager.cpp)
    target_compile_definitions(GameEngine PUBLIC GAME_DEV_TOOLS=1)
    target_link_libraries(GameEngine PUBLIC imgui)
endif ()

if (GAME_DEV_LOD_COLORS)
    target_compile_definitions(GameEngine PUBLIC GAME_DEV_LOD_COLORS=1)
endif ()

target_precompile_headers(GameEngine PRIVATE
        # Stdlib
        <vector> <string> <unordered_map> <unordered_set> <memory> <functional> <stack>
        # GLM
        <glm/glm.hpp>
        <glm/gtc/matrix_transform.hpp>
        <glm/gtc/type_ptr.hpp>
        # OpenGL
        <glad/glad.h>
        <GLFW/glfw3.h>

        #flecs
        <flecs.h>
)

target_compile_definitions(GameEngine PUBLIC
        $<$<CONFIG:Debug>:DEBUG_BUILD>
)

target_link_libraries(GameEngine
        PUBLIC
        glm                  # Game braucht glm
        glfw
        glad
        stb
        magic_enum
        ffmpeg
        miniaudio
        opengl32
        flecs
        fastNoise
)

# =========================================================
# Game (Executable)
# =========================================================
add_executable(Game
        Game/Game.cpp
        Game/Worlds/GreenFlora.cpp
        Game/Worlds/GreenFlora.h
        Game/Worlds/GreenFloraRuntime.cpp
        Game/Worlds/GreenFloraRuntime.h
        Game/Worlds/GreenFloraChunkObjects.cpp
        Game/Worlds/GreenFloraChunkObjects.h
        Game/Worlds/GreenFloraTerrain.h
        Game/player.cpp
        Game/player.h
        Game/Worlds/GreenFloraBiom.cpp
        Game/Worlds/GreenFloraBiom.h
)

target_link_libraries(Game
        GameEngine
)

target_precompile_headers(Game REUSE_FROM GameEngine)

add_custom_command(TARGET Game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_if_different
        ${FFMPEG_DIR}/bin/avcodec-62.dll
        ${FFMPEG_DIR}/bin/avformat-62.dll
        ${FFMPEG_DIR}/bin/avutil-60.dll
        ${FFMPEG_DIR}/bin/swscale-9.dll
        ${FFMPEG_DIR}/bin/swresample-6.dll
        $<TARGET_FILE_DIR:Game>
)

add_custom_command(TARGET Game POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${CMAKE_SOURCE_DIR}/assets"
        "$<TARGET_FILE_DIR:Game>/assets"

        COMMENT "Kopiere Game Assets..."
)

