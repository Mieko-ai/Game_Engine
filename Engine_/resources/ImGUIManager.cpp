#include "ImGUIManager.h"

#include <iostream>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#ifdef GAME_DEV_LOD_COLORS
#include "core/DevelopmentTools.h"
#include <algorithm>
#endif
#include <deque>

// Framerate Daten (static members)
namespace {
    std::deque<float> framerateHistory; // Speichert FPS-Werte
    const size_t maxHistorySize = 60; // 60 Sekunden Historie

    float lastMeasureTime = 0.0f;
    float accumulatedTime = 0.0f;
    int frameCount = 0;
    float currentFPS = 0.0f;

    float minFPS = 999999.0f;
    float maxFPS = 0.0f;
    float avgFPS = 0.0f;
}


void ImGUIManager::init(GLFWwindow *window) {
    // ImGui Context erstellen
    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO &io = ImGui::GetIO();
    (void) io;

    // Optional: Konfigurationsflags setzen
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard; // Tastaturnavigation
    io.ConfigFlags |= ImGuiConfigFlags_NavEnableGamepad; // Gamepad-Unterstützung
    // io.ConfigFlags |= ImGuiConfigFlags_DockingEnable;      // Docking (nur in docking Branch)

    // ImGui Style festlegen
    ImGui::StyleColorsDark();
    // ImGui::StyleColorsLight();
    // ImGui::StyleColorsClassic();

    // Backends initialisieren
    ImGui_ImplGlfw_InitForOpenGL(window, true);
    ImGui_ImplOpenGL3_Init("#version 330"); // GLSL Version passend zu deinem Projekt
    // Setup Platform/Renderer backends
}

void ImGUIManager::NewFrame() {
    ImGui_ImplOpenGL3_NewFrame();
    ImGui_ImplGlfw_NewFrame();
    ImGui::NewFrame();
}

void ImGUIManager::Render() {
    ImGui::Render();
    ImGui_ImplOpenGL3_RenderDrawData(ImGui::GetDrawData());
}

int ImGUI_EcsEntities = false;
int ImGUI_FramerateGraph = false;

void ImGUIManager::UpdateRenderFrame() {
    ImGUIManager::NewFrame();

    // MenuBar erstellen
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("Debug")) {
            if (ImGui::MenuItem("Ecs-Entities")) {
                ImGUI_EcsEntities = !ImGUI_EcsEntities;
            }
            if (ImGui::MenuItem("Framerate Logger")) {
                ImGUI_FramerateGraph = !ImGUI_FramerateGraph;
            }
#ifdef GAME_DEV_LOD_COLORS
            ImGui::Separator();
            ImGui::Checkbox("Chunk-LOD-Farben", &development::chunkLodColorsEnabled);
#endif
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    if (ImGUI_EcsEntities) {
        renderEcsDebugWindow();
    }
    if (ImGUI_FramerateGraph) {
        renderFramerateWindow();
    }
#ifdef GAME_DEV_LOD_COLORS
    if (development::chunkLodColorsEnabled) {
        renderChunkLodLegend();
    }
#endif

    // EINMAL Render aufrufen (für ALLE ImGui-Elemente)
    ImGUIManager::Render();

    //Rendering der Welt die gerade aktive ist
}

void ImGUIManager::Shutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}


SnapshotBuilder<std::vector<ImGuiEntityAnzeige> > ImGUIManager::EcsDebugCompontsSnapshot;
/*
void ImGUIManager::fillEntityBasicInfo(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    snapShot.entity = entity;

    if (ecs_datenbank.nameTag.has(entity)) {
        snapShot.nameTag = ecs_datenbank.nameTag.get(entity).name;
    } else {
        snapShot.nameTag = ""; // Leer wenn nicht vorhanden
    }

    if (ecs_datenbank.group.has(entity)) {
        snapShot.group = ecs_datenbank.group.get(entity).value;
    } else {
        snapShot.group = ""; // Leer wenn nicht vorhanden
    }
}

void ImGUIManager::fillEntityTransform(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    if (ecs_datenbank.transforms.has(entity)) {
        snapShot.position = ecs_datenbank.transforms.get(entity).position;
    } else {
        snapShot.position = glm::vec3(0.0f, 0.0f, 0.0f); // Default wenn nicht vorhanden
    }
}

void ImGUIManager::fillEntityPhysics(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    if (ecs_datenbank.rigidbodies.has(entity)) {
        snapShot.isGrounded = ecs_datenbank.rigidbodies.get(entity).isGrounded;
    } else {
        snapShot.isGrounded = false; // Default wenn nicht vorhanden
    }
}

void ImGUIManager::insertDataInSnapShotForDebugSystem(ImGuiEntityAnzeige &snapShot, Entity entity,
                                                      ecs::EcsDatenbank &ecs_datenbank) {
    fillEntityBasicInfo(snapShot, entity, ecs_datenbank);
    fillEntityTransform(snapShot, entity, ecs_datenbank);
    fillEntityPhysics(snapShot, entity, ecs_datenbank);
    snapShot.child = nullptr;
}

void ImGUIManager::buildEcsSnapShotForDebugSystem(ecs::EcsDatenbank &ecs_datenbank) {
    std::vector<ImGuiEntityAnzeige> ecsDebugComponts;

    for (Entity entityId = 0; entityId < ecs_datenbank.entityManager.entityCount(); ++entityId) {
        if (!ecs_datenbank.entityManager.isAlive(entityId)) continue;

        ImGuiEntityAnzeige snapShotForDebugSystem;
        insertDataInSnapShotForDebugSystem(snapShotForDebugSystem, entityId, ecs_datenbank);
        ecsDebugComponts.push_back(std::move(snapShotForDebugSystem));
    }

    EcsDebugCompontsSnapshot.buildSnapshot(std::move(ecsDebugComponts));
}
*/
void ImGUIManager::renderEntityHeader(const ImGuiEntityAnzeige &entityData) {
    std::string headerText;

    if (!entityData.nameTag.empty()) {
        headerText = entityData.nameTag + " (ID: " + std::to_string(entityData.entity) + ")";
    } else {
        headerText = "Entity " + std::to_string(entityData.entity);
    }

    ImGui::TextColored(ImVec4(0.5f, 0.8f, 1.0f, 1.0f), "%s", headerText.c_str());
}

void ImGUIManager::renderNameTag(const ImGuiEntityAnzeige &entityData) {
    if (!entityData.nameTag.empty()) {
        ImGui::BulletText("Name: %s", entityData.nameTag.c_str());
    }
}

void ImGUIManager::renderGroup(const ImGuiEntityAnzeige &entityData) {
    if (!entityData.group.empty()) {
        ImGui::BulletText("Group: %s", entityData.group.c_str());
    }
}

void ImGUIManager::renderPosition(const ImGuiEntityAnzeige &entityData) {
    // Nur anzeigen wenn Position nicht (0,0,0) ist
    // ODER du willst es immer anzeigen? Dann entferne die if-Bedingung
    if (entityData.position != glm::vec3(0.0f, 0.0f, 0.0f)) {
        ImGui::Text("Position: (%.2f, %.2f, %.2f)",
                    entityData.position.x,
                    entityData.position.y,
                    entityData.position.z);
    }
}

void ImGUIManager::renderGrounded(const ImGuiEntityAnzeige &entityData) {
    // Nur anzeigen wenn true? Oder immer?
    // Option 1: Immer anzeigen
    ImGui::Text("Grounded: %s", entityData.isGrounded ? "Yes" : "No");

    // Option 2: Nur wenn true
    // if (entityData.isGrounded) {
    //     ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "Grounded: Yes");
    // }
}

void ImGUIManager::renderChild(const ImGuiEntityAnzeige &entityData) {
    if (entityData.child != nullptr) {
        ImGui::Separator();
        ImGui::Text("Child:");
        ImGui::Indent();
        renderEntityNode(*entityData.child); // Rekursiv
        ImGui::Unindent();
    }
}

void ImGUIManager::renderEntityNode(const ImGuiEntityAnzeige &entityData) {
    // Tree Node Flags
    ImGuiTreeNodeFlags flags = ImGuiTreeNodeFlags_OpenOnArrow |
                               ImGuiTreeNodeFlags_OpenOnDoubleClick |
                               ImGuiTreeNodeFlags_SpanAvailWidth;

    // Label für Tree Node
    std::string nodeLabel = entityData.nameTag.empty()
                                ? "Entity " + std::to_string(entityData.entity)
                                : entityData.nameTag;

    bool nodeOpen = ImGui::TreeNodeEx(
        (void *) (intptr_t) entityData.entity,
        flags,
        "%s",
        nodeLabel.c_str()
    );

    if (nodeOpen) {
        ImGui::Indent();

        // Entity ID immer anzeigen
        ImGui::TextDisabled("ID: %llu", entityData.entity);

        // Nur vorhandene Daten anzeigen
        renderGroup(entityData);
        renderPosition(entityData);
        renderGrounded(entityData);

        // Child (falls vorhanden)
        renderChild(entityData);

        ImGui::Unindent();
        ImGui::TreePop();
    }
}

void ImGUIManager::renderEcsDebugWindow() {
    static bool isOpen = true;

    if (!isOpen) return;

    ImGui::Begin("ECS Debug System", &isOpen);

    // Snapshot holen
    const auto &snapshot = EcsDebugCompontsSnapshot.getSnapshot();

    // Header Info
    ImGui::Text("Total Entities: %zu", snapshot.size());
    ImGui::Separator();

    // Scrollable Region
    ImGui::BeginChild("EntityList", ImVec2(0, 0), true);

    // Alle Entities rendern
    for (const auto &entityData: snapshot) {
        renderEntityNode(entityData);
    }

    ImGui::EndChild();
    ImGui::End();
}


void ImGUIManager::updateFramerateData() {
    // Aktuelle Zeit holen
    float currentTime = static_cast<float>(glfwGetTime());
    float deltaTime = currentTime - lastMeasureTime;

    accumulatedTime += deltaTime;
    frameCount++;

    // Jede Sekunde die FPS berechnen
    if (accumulatedTime >= 1.0f) {
        currentFPS = static_cast<float>(frameCount) / accumulatedTime;

        // Zur Historie hinzufügen
        framerateHistory.push_back(currentFPS);

        // Historie auf maxHistorySize begrenzen
        if (framerateHistory.size() > maxHistorySize) {
            framerateHistory.pop_front();
        }

        // Min/Max/Avg berechnen
        if (currentFPS < minFPS) minFPS = currentFPS;
        if (currentFPS > maxFPS) maxFPS = currentFPS;

        float sum = 0.0f;
        for (float fps: framerateHistory) {
            sum += fps;
        }
        avgFPS = sum / static_cast<float>(framerateHistory.size());

        // Reset für nächste Messung
        accumulatedTime = 0.0f;
        frameCount = 0;
    }

    lastMeasureTime = currentTime;
}

void ImGUIManager::renderFramerateGraph() {
    if (framerateHistory.empty()) return;

    // Daten in Array für ImGui konvertieren
    std::vector<float> values(framerateHistory.begin(), framerateHistory.end());

    // Graph zeichnen
    ImGui::PlotLines(
        "##FPSGraph",
        values.data(),
        static_cast<int>(values.size()),
        0,
        nullptr,
        0.0f,
        maxFPS * 1.2f, // Y-Achse etwas höher als Max
        ImVec2(0, 150) // Größe des Graphs
    );

    // Zeitachse beschriften
    ImGui::TextDisabled("← %zu seconds ago", framerateHistory.size());
}

void ImGUIManager::renderFramerateStats() {
    ImGui::Text("Current FPS:");
    ImGui::SameLine();
    ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "%.1f", currentFPS);

    ImGui::Separator();

    ImGui::Columns(3, "stats", false);

    // Min
    ImGui::Text("Min:");
    ImGui::TextColored(ImVec4(1.0f, 0.0f, 0.0f, 1.0f), "%.1f", minFPS);
    ImGui::NextColumn();

    // Avg
    ImGui::Text("Avg:");
    ImGui::TextColored(ImVec4(1.0f, 1.0f, 0.0f, 1.0f), "%.1f", avgFPS);
    ImGui::NextColumn();

    // Max
    ImGui::Text("Max:");
    ImGui::TextColored(ImVec4(0.0f, 1.0f, 0.0f, 1.0f), "%.1f", maxFPS);

    ImGui::Columns(1);

    ImGui::Separator();

    // Frame Time
    float frameTime = currentFPS > 0 ? 1000.0f / currentFPS : 0.0f;
    ImGui::Text("Frame Time: %.2f ms", frameTime);

    ImGui::Separator();

    // Reset Button
    if (ImGui::Button("Reset Statistics")) {
        framerateHistory.clear();
        minFPS = 999999.0f;
        maxFPS = 0.0f;
        avgFPS = 0.0f;
    }
}

void ImGUIManager::renderFramerateWindow() {
    static bool isOpen = true;

    if (!isOpen) return;

    ImGui::Begin("Framerate Logger", &isOpen);

    // Daten aktualisieren
    updateFramerateData();

    // Stats anzeigen
    renderFramerateStats();

    ImGui::Separator();

    // Graph anzeigen
    ImGui::Text("FPS History (last %zu seconds):", framerateHistory.size());
    renderFramerateGraph();

    ImGui::End();
}

#ifdef GAME_DEV_LOD_COLORS
void ImGUIManager::renderChunkLodLegend() {
    ImGui::Begin("Chunk-LOD-Farblegende");
    ImGui::TextUnformatted("Farbe zeigt die tatsaechlich gerenderte LOD-Stufe:");

    struct LodColorEntry {
        const char* label;
        ImVec4 color;
    };
    static const LodColorEntry colors[] = {
        {"LOD 0", ImVec4(0.10f, 1.00f, 0.08f, 1.0f)},
        {"LOD 1", ImVec4(0.00f, 0.80f, 1.00f, 1.0f)},
        {"LOD 3", ImVec4(0.65f, 0.08f, 1.00f, 1.0f)},
        {"LOD 4", ImVec4(1.00f, 0.05f, 0.80f, 1.0f)},
        {"LOD 5", ImVec4(1.00f, 0.82f, 0.00f, 1.0f)},
        {"LOD 6", ImVec4(1.00f, 0.04f, 0.02f, 1.0f)},
        {"LOD 7+", ImVec4(1.00f, 0.18f, 0.48f, 1.0f)},
    };
    for (const LodColorEntry& entry : colors) {
        ImGui::PushID(entry.label);
        ImGui::ColorButton("##lod-color", entry.color,
                           ImGuiColorEditFlags_NoTooltip | ImGuiColorEditFlags_NoDragDrop,
                           ImVec2(18.0f, 18.0f));
        ImGui::SameLine();
        ImGui::TextUnformatted(entry.label);
        ImGui::PopID();
    }

    const auto& bands = development::chunkLodBands;
    const int starts[] = {0, bands[0] + 1, bands[1] + 1, bands[2] + 1,
                          bands[3] + 1, bands[4] + 1};
    const int ends[] = {bands[0], bands[1], bands[2], bands[3], bands[4],
                        development::chunkLodFullRadius};
    const int nearLods[] = {0, 1, 3, 4, 5, 6};
    ImGui::Separator();
    ImGui::TextUnformatted("Nahband-Reichweiten (Chunks):");
    for (int i = 0; i < 6; ++i) {
        if (ends[i] < starts[i]) continue;
        ImGui::Text("LOD %d: %d-%d", nearLods[i], starts[i], ends[i]);
    }
    if (development::chunkLodFullRadius < development::chunkLodRenderDistance) {
        const int fullRadius = development::chunkLodFullRadius;
        const int renderDistance = development::chunkLodRenderDistance;
        int fullLod = fullRadius <= bands[0] ? 0
                    : fullRadius <= bands[1] ? 1
                    : fullRadius <= bands[2] ? 3
                    : fullRadius <= bands[3] ? 4
                    : fullRadius <= bands[4] ? 5 : 6;
        const int farBaseLod = std::clamp(fullLod, 4, 7);
        const int farChunkEnd = std::min(renderDistance,
                                         fullRadius + development::chunkLodFarChunkBand);
        const int baseEnd = std::min(farChunkEnd, fullRadius + 24);
        if (baseEnd > fullRadius)
            ImGui::Text("Fern-Chunk-Tiles LOD %d: %d-%d",
                        farBaseLod, fullRadius + 1, baseEnd);
        if (farChunkEnd > fullRadius + 24)
            ImGui::Text("Fern-Chunk-Tiles LOD 7: %d-%d",
                        fullRadius + 25, farChunkEnd);
        if (renderDistance > farChunkEnd)
            ImGui::Text("Fern-Regionen: LOD 7 (jenseits der Chunk-Tiles)");
    }
    ImGui::TextDisabled("Distanz = Chebyshev-Abstand zur Kamera.");
    ImGui::End();
}
#endif
