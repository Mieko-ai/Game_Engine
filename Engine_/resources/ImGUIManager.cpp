#include "ImGUIManager.h"

#include <iostream>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"
#include <glm/vec4.hpp>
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

    bool colliderDebugWindowOpen = false;
    std::vector<ColliderDebugBox> entityColliderBoxes;
    std::vector<ColliderDebugBox> terrainColliderBoxes;
    glm::mat4 colliderDebugViewProj{1.0f};
    glm::vec3 colliderDebugRebase{0.0f};
    int colliderDebugViewportWidth = 0;
    int colliderDebugViewportHeight = 0;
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
            if (ImGui::BeginMenu("Collider anzeigen")) {
                uint8_t entityTypes = colliderDebugSettings::visibleEntityTypes.load(std::memory_order_relaxed);
                bool showSolid = (entityTypes & COLLIDER_DEBUG_SOLID) != 0;
                bool showHitbox = (entityTypes & COLLIDER_DEBUG_HITBOX) != 0;
                bool showAttackbox = (entityTypes & COLLIDER_DEBUG_ATTACKBOX) != 0;
                bool showTrigger = (entityTypes & COLLIDER_DEBUG_TRIGGER) != 0;
                bool showTerrain = colliderDebugSettings::showTerrain.load(std::memory_order_relaxed);
                ImGui::MenuItem("Solide Entity-Collider", nullptr, &showSolid);
                ImGui::MenuItem("Hitbox-Collider", nullptr, &showHitbox);
                ImGui::MenuItem("Attackbox-Collider", nullptr, &showAttackbox);
                ImGui::MenuItem("Trigger-Collider", nullptr, &showTrigger);
                ImGui::MenuItem("Wand / Terrain", nullptr, &showTerrain);
                entityTypes = 0;
                if (showSolid) entityTypes |= COLLIDER_DEBUG_SOLID;
                if (showHitbox) entityTypes |= COLLIDER_DEBUG_HITBOX;
                if (showAttackbox) entityTypes |= COLLIDER_DEBUG_ATTACKBOX;
                if (showTrigger) entityTypes |= COLLIDER_DEBUG_TRIGGER;
                colliderDebugSettings::visibleEntityTypes.store(entityTypes, std::memory_order_relaxed);
                colliderDebugSettings::showTerrain.store(showTerrain, std::memory_order_relaxed);
                ImGui::MenuItem("Collider-Reichweite einstellen", nullptr, &colliderDebugWindowOpen);
                ImGui::EndMenu();
            }
            ImGui::Separator();
            // Wirkt sofort: der Schalter geht nur in den Fragment-Shader, die
            // Kantenmaske liegt unabhängig davon im Mesh (kein Remesh nötig).
            ImGui::Checkbox("Block-Rand-Overlay", &development::blockOverlayEnabled);
#ifdef GAME_DEV_LOD_COLORS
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
    if (colliderDebugWindowOpen) {
        bool isOpen = colliderDebugWindowOpen;
        ImGui::Begin("Collider Debug", &isOpen);
        int radius = colliderDebugSettings::terrainRadius.load(std::memory_order_relaxed);
        if (ImGui::SliderInt("Wand-Collider Radius (Blöcke)", &radius, 1, 16))
            colliderDebugSettings::terrainRadius.store(radius, std::memory_order_relaxed);
        ImGui::TextColored(ImVec4(0.2f, 0.85f, 1.0f, 1.0f), "Wand / Terrain");
        ImGui::SameLine();
        ImGui::Text("blau");
        ImGui::TextColored(ImVec4(0.25f, 1.0f, 0.3f, 1.0f), "Solid");
        ImGui::SameLine();
        ImGui::Text("grün");
        ImGui::TextColored(ImVec4(1.0f, 0.25f, 0.25f, 1.0f), "Hitbox");
        ImGui::SameLine();
        ImGui::Text("rot");
        ImGui::TextColored(ImVec4(1.0f, 0.55f, 0.1f, 1.0f), "Attackbox");
        ImGui::SameLine();
        ImGui::Text("orange");
        ImGui::TextColored(ImVec4(0.2f, 0.9f, 1.0f, 1.0f), "Trigger");
        ImGui::SameLine();
        ImGui::Text("türkis");
        ImGui::End();
        colliderDebugWindowOpen = isOpen;
    }
    renderColliderDebugOverlay();
#ifdef GAME_DEV_LOD_COLORS
    if (development::chunkLodColorsEnabled) {
        renderChunkLodLegend();
    }
#endif

    // EINMAL Render aufrufen (für ALLE ImGui-Elemente)
    ImGUIManager::Render();

    //Rendering der Welt die gerade aktive ist
}

void ImGUIManager::setColliderDebugSnapshot(
    const std::vector<ColliderDebugBox>& entityBoxes,
    const std::vector<ColliderDebugBox>& terrainBoxes,
    const glm::mat4& viewProj, const glm::vec3& rebaseOrigin,
    int viewportWidth, int viewportHeight) {
    const uint8_t visibleTypes = colliderDebugSettings::visibleEntityTypes.load(std::memory_order_relaxed);
    if (visibleTypes != 0) entityColliderBoxes = entityBoxes;
    else entityColliderBoxes.clear();

    if (colliderDebugSettings::showTerrain.load(std::memory_order_relaxed))
        terrainColliderBoxes = terrainBoxes;
    else
        terrainColliderBoxes.clear();

    colliderDebugViewProj = viewProj;
    colliderDebugRebase = rebaseOrigin;
    colliderDebugViewportWidth = viewportWidth;
    colliderDebugViewportHeight = viewportHeight;
}

void ImGUIManager::renderColliderDebugOverlay() {
    const uint8_t visibleTypes = colliderDebugSettings::visibleEntityTypes.load(std::memory_order_relaxed);
    const bool showTerrain = colliderDebugSettings::showTerrain.load(std::memory_order_relaxed);
    if ((visibleTypes == 0 && !showTerrain) || colliderDebugViewportWidth <= 0 ||
        colliderDebugViewportHeight <= 0)
        return;

    static constexpr int edges[12][2] = {
        {0, 1}, {0, 2}, {0, 4}, {1, 3}, {1, 5}, {2, 3},
        {2, 6}, {3, 7}, {4, 5}, {4, 6}, {5, 7}, {6, 7}
    };
    auto* drawList = ImGui::GetBackgroundDrawList();
    const ImVec2 displaySize = ImGui::GetIO().DisplaySize;
    const float width = displaySize.x > 0.0f ? displaySize.x : static_cast<float>(colliderDebugViewportWidth);
    const float height = displaySize.y > 0.0f ? displaySize.y : static_cast<float>(colliderDebugViewportHeight);

    const auto drawBox = [&](const ColliderDebugBox& box, ImU32 color) {
        ImVec2 points[8];
        for (int i = 0; i < 8; ++i) {
            const glm::vec3 sign((i & 1) ? 1.0f : -1.0f,
                                 (i & 2) ? 1.0f : -1.0f,
                                 (i & 4) ? 1.0f : -1.0f);
            const glm::vec3 relative = box.center + sign * (box.size * 0.5f) - colliderDebugRebase;
            const glm::vec4 clip = colliderDebugViewProj * glm::vec4(relative, 1.0f);
            if (clip.w <= 0.001f) return; // Box liegt hinter der Kamera/nahe Clip-Ebene.
            const float invW = 1.0f / clip.w;
            const float ndcX = clip.x * invW;
            const float ndcY = clip.y * invW;
            points[i] = ImVec2((ndcX * 0.5f + 0.5f) * width,
                               (1.0f - (ndcY * 0.5f + 0.5f)) * height);
        }
        for (const auto& edge : edges)
            drawList->AddLine(points[edge[0]], points[edge[1]], color, 1.25f);
    };

    for (const ColliderDebugBox& box : terrainColliderBoxes) {
        if (showTerrain) drawBox(box, IM_COL32(50, 210, 255, 220));
    }
    for (const ColliderDebugBox& box : entityColliderBoxes) {
        uint8_t enabled = static_cast<uint8_t>(box.types & visibleTypes);
        if (!enabled) continue;

        ImU32 color = IM_COL32(60, 255, 80, 230);
        if (enabled & COLLIDER_DEBUG_ATTACKBOX) color = IM_COL32(255, 140, 35, 240);
        else if (enabled & COLLIDER_DEBUG_HITBOX) color = IM_COL32(255, 65, 65, 240);
        else if (enabled & COLLIDER_DEBUG_TRIGGER) color = IM_COL32(40, 230, 220, 240);
        drawBox(box, color);
    }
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
    ImGui::Text("Render FPS (VSync aus):");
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
    ImGui::Text("Render Frame Time: %.2f ms", frameTime);
    ImGui::TextDisabled("Spiel-Updates laufen mit maximal 120 Hz; sichtbare Bilder hängen vom Monitor ab.");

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
    const int nearLods[] = {0, 1, 3, 4, 5, 6};
    ImGui::Separator();
    ImGui::TextUnformatted("Nahband-Reichweiten (Chunks):");
    int bandStart = 0;
    for (int i = 0; i < 6; ++i) {
        const int configuredEnd = i < 5 ? bands[i] : development::chunkLodFullRadius;
        const int bandEnd = std::min(configuredEnd, development::chunkLodFullRadius);
        if (bandEnd >= bandStart)
            ImGui::Text("LOD %d: %d-%d", nearLods[i], bandStart, bandEnd);
        bandStart = configuredEnd + 1;
    }
    if (development::chunkLodFullRadius < development::chunkLodRenderDistance) {
        const int fullRadius = development::chunkLodFullRadius;
        const int renderDistance = development::chunkLodRenderDistance;
        const int farBandEnd = fullRadius + development::chunkLodFarChunkBand;
        const int lastChunkTileDist =
            (((farBandEnd + 7) / 8 + 1) - 1) * 8 + 7;
        const bool regionFar = development::chunkLodRegionFarEnabled &&
                               farBandEnd < renderDistance;
        const int farChunkEnd = regionFar
            ? std::min(renderDistance, lastChunkTileDist) : renderDistance;
        auto farLodAt = [&](int dist) {
            const int distanceLod = dist <= bands[0] ? 0
                                  : dist <= bands[1] ? 1
                                  : dist <= bands[2] ? 3
                                  : dist <= bands[3] ? 4
                                  : dist <= bands[4] ? 5 : 6;
            if (dist > lastChunkTileDist) return 7;
            return std::clamp(distanceLod, 4, 6);
        };

        int runStart = fullRadius + 1;
        int runLod = runStart <= farChunkEnd ? farLodAt(runStart) : -1;
        for (int dist = runStart + 1; dist <= farChunkEnd; ++dist) {
            const int lod = farLodAt(dist);
            if (lod != runLod) {
                ImGui::Text("Fern-Chunk-Tiles LOD %d: %d-%d", runLod, runStart, dist - 1);
                runStart = dist;
                runLod = lod;
            }
        }
        if (runLod >= 0)
            ImGui::Text("Fern-Chunk-Tiles LOD %d: %d-%d", runLod, runStart, farChunkEnd);
        if (regionFar && renderDistance > farChunkEnd)
            ImGui::Text("Fern-Regionen: LOD 7 (äußerer, region-ausgerichteter Ring)");
    }
    ImGui::TextDisabled("Distanz = Chebyshev-Abstand zur Kamera.");
    ImGui::End();
}
#endif
