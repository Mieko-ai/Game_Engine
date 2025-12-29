#include <random>
#include "glad/glad.h"
#include "GLFW/glfw3.h"
#include <iostream>
#include <iomanip>



#include "ecs/EcsDatenbank.h"

#include <vector>

#include "Engine/include/world/WorldBase.h"
#include "Engine/Src/Resources/ShaderLibary.h"
#include "Engine/src/Resources/TextureManager.h"
#include "Game/New2DTextWorld.h"
#include "lib/ImGUI/imgui-master/imgui.h"


// Besser: explizit nullptr initialisieren
WorldBase *currentUserWorld = nullptr;

using namespace ecs;

// KORREKTE Deklaration: Signatur muss zur Definition passen
void setCurrentWorld(WorldBase &world_reference);

void processAllGpuJobsOnce(Loaderloop &loader) {
    std::vector<GpuLoadRequest> gpuRequests;

    TextureManager::processPendingUploads();

    loader.requestGpuQueue_.drain_into(gpuRequests);
    for (const auto &data: gpuRequests) {
        EntityLoader loaderLocal;
        GpuWorldUpdate update = loaderLocal.loadGpuEntity(data);
        loader.readyGpuApplyQueue_.push(update);
    }
}

int main() {
    Window renderWindow(1000, 700, "GameEngine");
    if (!renderWindow.init()) return -1; // ✅

    // Deine ECS/Daten
    //

    TextureManager::init();// ✅
    ShaderLibrary::init();// ✅
    EcsDatenbank world_entities;// ✅
    Loaderloop loader(std::numeric_limits<size_t>::max());


    // Konkrete Welt erzeugen – muss die gesamte Render-Schleife überleben
    // Window brauchst du um die die Projektion zu bekommen


    // (Optional) z. B. Tiefentest aktivieren, falls dein Shader/Draw das braucht
    glEnable(GL_DEPTH_TEST);// ✅
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA); // Standard für nicht-premultiplied Alpha
    glEnable(GL_BLEND);// ✅


    glDepthFunc(GL_LESS);// ✅
    glDisable(GL_CULL_FACE);// ✅

    glEnable(GL_STENCIL_TEST);// ✅
    glStencilOp(GL_KEEP, GL_KEEP, GL_REPLACE);// ✅



    double last = glfwGetTime();// ✅

    // FPS-Zähler: akkumuliert Frames und gibt einmal pro Sekunde aus
    double fpsTimerStart = last;
    int frameCount = 0;
    double fps = 0.0;

 //   New2DTextWorld overworld(world_entities, loader, &renderWindow);


    processAllGpuJobsOnce(loader);
    std::vector<GpuLoadRequest> gpuRequests;

  //  setCurrentWorld(overworld);

    // 1. Textur-Uploads, falls dein TextureManager sowas aktuell hat

    // 2. Mesh-/GPU-Entity-Jobs
    loader.requestGpuQueue_.drain_into(gpuRequests);



 //   ImGUIManager::Init(renderWindow.getGLFWwindow());


    while (!gpuRequests.empty()) {
        TextureManager::processPendingUploads();
        for (const auto &data: gpuRequests) {
            EntityLoader loaderLocal;
            GpuWorldUpdate update = loaderLocal.loadGpuEntity(data);
            loader.readyGpuApplyQueue_.push(update);
        }
        loader.requestGpuQueue_.drain_into(gpuRequests);
        std::this_thread::sleep_for(std::chrono::milliseconds(20000));
    }

    currentUserWorld->startUpdateLoop();

    bool ImGUITestWindowOpen = true;

    while (!renderWindow.shouldClose()) {
        renderWindow.processInput();    // ✅


        double now = glfwGetTime();// ✅
        double deltaTime = now - last; // vergangene Zeit in Sekunden// ✅
        last = now;// ✅


        // FPS: Frame mitzählen und 1x/Sekunde ausgeben
        ++frameCount;
        if (now - fpsTimerStart >= 1.0) {
            fps = static_cast<double>(frameCount) / (now - fpsTimerStart);
        //    std::cout << "\rFPS: " << std::fixed << std::setprecision(1) << fps << std::flush;
            fpsTimerStart = now;
            frameCount = 0;
        }


/*
        ImGUIManager::NewFrame();

        // MenuBar erstellen
        if (ImGui::BeginMainMenuBar()) {
            if (ImGui::BeginMenu("Debug")) {
                if (ImGui::MenuItem("Im GUI-Test")) {
                    ImGUITestWindowOpen = !ImGUITestWindowOpen;
                }
                ImGui::EndMenu();
            }
            ImGui::EndMainMenuBar();
        }

        // Debug Window (nur wenn geöffnet)
        if (ImGUITestWindowOpen) {
            ImGui::Begin("Debug Window");
            ImGui::Text("FPS: %.1f", ImGui::GetIO().Framerate);
            ImGui::Text("Hallo ImGui!");
            
            if (ImGui::Button("Test Button")) {
                std::cout << "Button wurde geklickt!" << std::endl;
            }
            
            if (ImGui::Button("Öffne Popup"))
                ImGui::OpenPopup("Mein Popup");

            if (ImGui::BeginPopup("Mein Popup")) {
                ImGui::Text("Popup Inhalt");
                ImGui::EndPopup();
            }
            
            if (ImGui::BeginPopupModal("Bestätigung", nullptr)) {
                ImGui::Text("Bist du sicher?");
                if (ImGui::Button("Ja")) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
            }

            ImGui::Text("Fahre mit der Maus drüber");
            if (ImGui::IsItemHovered())
                ImGui::SetTooltip("Dies ist ein Tooltip!");

            if (ImGui::BeginTabBar("MyTabBar")) {
                if (ImGui::BeginTabItem("Tab 1")) {
                    ImGui::Text("Inhalt von Tab 1");
                    if (ImGui::BeginTable("Tabelle", 3)) {
                        ImGui::TableNextRow();
                        ImGui::TableNextColumn(); ImGui::Text("Zelle 1");
                        ImGui::TableNextColumn(); ImGui::Text("Zelle 2");
                        ImGui::EndTable();
                    }
                    ImGui::EndTabItem();
                }
                if (ImGui::BeginTabItem("Tab 2")) {
                    ImGui::Text("Inhalt von Tab 2");
                    ImGui::EndTabItem();
                }
                ImGui::EndTabBar();
            }

            ImGui::End();
        }

        // EINMAL Render aufrufen (für ALLE ImGui-Elemente)
        ImGUIManager::Render();

        //Rendering der Welt die gerade aktive ist

*/

        // TODO: Events, Timing, etc.

        auto newTexIDs = TextureManager::processPendingUploads();
        loader.requestGpuQueue_.drain_into(gpuRequests);
        for (const auto &data: gpuRequests) {
            EntityLoader loaderLocal;
            GpuWorldUpdate update = loaderLocal.loadGpuEntity(data);
            loader.readyGpuApplyQueue_.push(update);
        }
        gpuRequests.clear();
    }

    //Textur übergeben


    loader.stop();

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
