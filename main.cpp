#include <glad/glad.h>
#include <GLFW/glfw3.h>

#include "core/TextureManager.h"
#include "core/Window.h"

#include "ecs/World_Entities.h"
#include "include/Resource Manager/MeshLibrary.h"
#include "world/Overworld.h"

#include <vector>


// Besser: explizit nullptr initialisieren
WorldBase *currentUserWorld = nullptr;

using namespace ecs;

// KORREKTE Deklaration: Signatur muss zur Definition passen
void setCurrentWorld(WorldBase &world_reference);

int main() {
    Window renderWindow(600, 600, "GameEngine");
    if (!renderWindow.init()) return -1;

    // Deine ECS/Daten
    //

    TextureManager::init();

    World_Entities world_entities;
    Entity_Loader loader;


    // Konkrete Welt erzeugen – muss die gesamte Render-Schleife überleben
    // Window brauchst du um die die Projektion zu bekommen
    Overworld overworld(world_entities, loader, &renderWindow);


    // Pointer setzen, bevor die Schleife startet
    setCurrentWorld(overworld);

    // (Optional) z. B. Tiefentest aktivieren, falls dein Shader/Draw das braucht
    glEnable(GL_DEPTH_TEST);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // Standard für nicht-premultiplied Alpha
    glEnable(GL_BLEND);


    glDepthFunc(GL_LESS);
    glDisable(GL_CULL_FACE);


    double last = glfwGetTime();

    std::vector<GpuLoadRequest> gpuRequests;

    while (!renderWindow.shouldClose()) {
        renderWindow.processInput();

        double now = glfwGetTime();
        double deltaTime = now - last; // vergangene Zeit in Sekunden
        last = now;

        // DeltaTime messen
        double ms = deltaTime * 1000.0;
        //    printf("Framezeit: %.3f ms (%.1f FPS)\n", ms, 1.0/deltaTime);

        glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
        glClearColor(0.2f, 0.3f, 0.3f, 1.0f);

        //Rendering der Welt die gerade aktive ist
        if (currentUserWorld) {
            currentUserWorld->renderAllEntities(deltaTime);
        }

        renderWindow.swapBuffers();
        glfwPollEvents();
        // TODO: Events, Timing, etc.

        auto newTexIDs = TextureManager::processPendingUploads();
        // Mesh-Loading
        loader.requestGpuQueue_.drain_into(gpuRequests);
        for (const auto &data: gpuRequests) {
            MeshID meshID = MeshLibrary::getOrCreateID(data.mesh_path);
            //      std::cout << "meshes werden geladen: " << data.entityId << "\n";
            world_entities.mesh_key.emplace(data.entityId, Mesh_key{meshID});
            // 1. Prüfen ob die Textur wirklich fertig auf der GPU liegt

            // Check ob Textur-Handle schon ready ist
            if (!TextureManager::isTextureReady(data.texture_handle)) {
                // Textur noch nicht auf GPU -> wir können diesem Entity
                // noch KEINE finale textureID geben.
                // Option: wir merken uns erstmal nur den Handle, zur späteren Übergabe.
                world_entities.texture_handle.emplace(data.entityId, Texture_Handle{data.texture_handle});
                //        std::cout << "data handle: " << data.texture_handle << "\n";

                continue;
            }
            //      std::cout << "data handle: " << data.texture_handle << "\n";

            // Textur ist jetzt fertig -> finale IDs in ECS reinschreiben
            int finalTexID = TextureManager::getTextureIDFromHandle(data.texture_handle);
            int baseLayer = TextureManager::getBaseLayerFromHandle(data.texture_handle);
            int frameCount = TextureManager::getFrameCountFromHandle(data.texture_handle);

            world_entities.textures.emplace(
                data.entityId,
                TextureComponent{
                    finalTexID,
                    baseLayer,
                    0,
                    frameCount
                }
            );

            world_entities.animations.emplace(
                data.entityId,
                data.animation_set
            );

            world_entities.animation_states.emplace(data.entityId,
                                                    AnimationStateComponent{
                                                        "idle", 0
                                                    }
            );
            //Todo Animationstant
            TextureManager::setMeshForTexture(finalTexID, meshID);
        }

        gpuRequests.clear();
    }

    //Textur übergeben


    loader.stop();
    currentUserWorld->stop();
    renderWindow.terminate();
    return 0;
}


// Definition – setzt den globalen Pointer auf eine existierende Welt.
// WICHTIG: Die referenzierte Welt (overworld) muss länger leben als die Nutzung.
void setCurrentWorld(WorldBase &world_reference) {
    currentUserWorld = &world_reference;
}

/*
void temporär() {
    // 1. Nach OpenGL Context:
    TextureManager::init();

    // 2. Irgendwo im Asset-Load Code:
    int runCycleTexID = TextureManager::registerTexture(
        "assets/player.style/run.png",
        64,   // frameWidth
        64,   // frameHeight
        6     // frameCount (6 Frames nebeneinander)
    );

    // Nochmal das gleiche registrieren -> gleiche ID zurück, kein Doppel-Upload
    int againSame = TextureManager::registerTexture(
        "assets/player.style/run.png",
        64,
        64,
        6
    ); // againSame == runCycleTexID

    // Mesh binden (z. B. quad mesh)
    TextureManager::setMeshForTexture(runCycleTexID, meshID_playerQuad);

    // 3. Beim Rendern eines Entities:
    TextureManager::bindTextureArray(runCycleTexID, 0);   // bind auf Texture Unit 0
    shader.setInt("uTextureArray", 0);

    // Für dieses Entity z. B. Frame 3:
    int baseLayer      = TextureManager::getBaseLayer(runCycleTexID);
    int instanceLayer  = baseLayer + 3; // kommt in deine Instance3D.textureLayer

}
*/
