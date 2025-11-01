#include <glad/glad.h>
#include <GLFW/glfw3.h>
#include "core/Window.h"

#include "ecs/World_Entities.h"
#include "include/Resource Manager/EntityManager.h"
#include "include/Resource Manager/MeshLibrary.h"
#include "world/Overworld.h"


// Besser: explizit nullptr initialisieren
WorldBase* currentUserWorld = nullptr;

using namespace ecs;

// KORREKTE Deklaration: Signatur muss zur Definition passen
void setCurrentWorld(WorldBase& world_reference);

int main() {
    Window renderWindow(600, 600, "GameEngine");
    if (!renderWindow.init()) return -1;

    // Deine ECS/Daten
    //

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

            currentUserWorld->renderAllEntities();
        }

        renderWindow.swapBuffers();
        glfwPollEvents();
        // TODO: Events, Timing, etc.

        // Mesh-Loading
        for (const auto& data : loader.requestGpuQueue_.drain()) {
            MeshID meshID = MeshLibrary::getOrCreateID(data.path);
      //      std::cout << "meshes werden geladen: " << data.entityId << "\n";
            world_entities.mesh_key.emplace(data.entityId, Mesh_key{meshID});
        }
    }

    loader.stop();
    MeshLibrary::shutdown();
    renderWindow.terminate();
    return 0;
}

// Definition – setzt den globalen Pointer auf eine existierende Welt.
// WICHTIG: Die referenzierte Welt (overworld) muss länger leben als die Nutzung.
void setCurrentWorld(WorldBase& world_reference) {
    currentUserWorld = &world_reference;
}
