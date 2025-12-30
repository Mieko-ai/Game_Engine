#include "ImGUIManager.h"

#include <iostream>

#include "imgui.h"
#include "imgui_impl_glfw.h"
#include "imgui_impl_opengl3.h"



void ImGUIManager::Init(GLFWwindow *window) {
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

void ImGUIManager::UpdateRenderFrame() {
    ImGUIManager::NewFrame();

    // MenuBar erstellen
    if (ImGui::BeginMainMenuBar()) {
        if (ImGui::BeginMenu("Debug")) {
            if (ImGui::MenuItem("Ecs-Entities")) {
                ImGUI_EcsEntities = !ImGUI_EcsEntities;
            }
            ImGui::EndMenu();
        }
        ImGui::EndMainMenuBar();
    }

    // Debug Window (nur wenn geöffnet)
    if (ImGUI_EcsEntities) {
        renderEcsDebugWindow();

    }

    // EINMAL Render aufrufen (für ALLE ImGui-Elemente)
    ImGUIManager::Render();

    //Rendering der Welt die gerade aktive ist
}

void ImGUIManager::Shutdown() {
    ImGui_ImplOpenGL3_Shutdown();
    ImGui_ImplGlfw_Shutdown();
    ImGui::DestroyContext();
}


SnapshotBuilder<std::vector<ImGuiEntityAnzeige>> ImGUIManager::EcsDebugCompontsSnapshot;

void ImGUIManager::fillEntityBasicInfo(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    snapShot.entity = entity;

    if (ecs_datenbank.nameTag.has(entity)) {
        snapShot.nameTag = ecs_datenbank.nameTag.get(entity).name;
    } else {
        snapShot.nameTag = "";  // Leer wenn nicht vorhanden
    }

    if (ecs_datenbank.group.has(entity)) {
        snapShot.group = ecs_datenbank.group.get(entity).value;
    } else {
        snapShot.group = "";  // Leer wenn nicht vorhanden
    }
}

void ImGUIManager::fillEntityTransform(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    if (ecs_datenbank.transforms.has(entity)) {
        snapShot.position = ecs_datenbank.transforms.get(entity).position;
    } else {
        snapShot.position = glm::vec3(0.0f, 0.0f, 0.0f);  // Default wenn nicht vorhanden
    }
}

void ImGUIManager::fillEntityPhysics(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
    if (ecs_datenbank.rigidbodies.has(entity)) {
        snapShot.isGrounded = ecs_datenbank.rigidbodies.get(entity).isGrounded;
    } else {
        snapShot.isGrounded = false;  // Default wenn nicht vorhanden
    }
}

void ImGUIManager::insertDataInSnapShotForDebugSystem(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank) {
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
        renderEntityNode(*entityData.child);  // Rekursiv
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
        (void*)(intptr_t)entityData.entity,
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
    const auto& snapshot = EcsDebugCompontsSnapshot.getSnapshot();

    // Header Info
    ImGui::Text("Total Entities: %zu", snapshot.size());
    ImGui::Separator();

    // Scrollable Region
    ImGui::BeginChild("EntityList", ImVec2(0, 0), true);

    // Alle Entities rendern
    for (const auto& entityData : snapshot) {
        renderEntityNode(entityData);
    }

    ImGui::EndChild();
    ImGui::End();
}