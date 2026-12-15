//
// Created by Konstantin on 22.12.2025.
//

#ifndef GAME_ENVIROMENT_IMGUIMANAGER_H
#define GAME_ENVIROMENT_IMGUIMANAGER_H
#include <memory>
#include <string>
#include <vector>

#include "core/SnapshotBuilder.h"
#include "render/ColliderDebug.h"
#include <resources/EcsComponents.h>
#include "GLFW/glfw3.h"
#include <glm/mat4x4.hpp>
#include "glm/vec3.hpp"

struct ImGuiEntityAnzeige {
    Entity entity;
    std::string nameTag;

    std::string group;
    glm::vec3 position;

    bool isGrounded;

    std::shared_ptr<ImGuiEntityAnzeige> child;
};

class ImGUIManager {
public:
    static void init(GLFWwindow *window);

    static void NewFrame();

    static void Render();

    static void UpdateRenderFrame();

    static void setColliderDebugSnapshot(
        const std::vector<ColliderDebugBox>& entityBoxes,
        const std::vector<ColliderDebugBox>& terrainBoxes,
        const glm::mat4& viewProj, const glm::vec3& rebaseOrigin,
        int viewportWidth, int viewportHeight);

    static void Shutdown();


  //  static void buildEcsSnapShotForDebugSystem(ecs::EcsDatenbank &ecs_datenbank);
    static void renderEcsDebugWindow();


private:
    static SnapshotBuilder<std::vector<ImGuiEntityAnzeige>> EcsDebugCompontsSnapshot;
    // Snapshot-Erstellung
 //   static void insertDataInSnapShotForDebugSystem(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank);
 //   static void fillEntityBasicInfo(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank);
 //   static void fillEntityTransform(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank);
 //   static void fillEntityPhysics(ImGuiEntityAnzeige &snapShot, Entity entity, ecs::EcsDatenbank &ecs_datenbank);

    // Rendering - nur ImGuiEntityAnzeige Daten
    static void renderEntityNode(const ImGuiEntityAnzeige &entityData);
    static void renderEntityHeader(const ImGuiEntityAnzeige &entityData);
    static void renderNameTag(const ImGuiEntityAnzeige &entityData);
    static void renderGroup(const ImGuiEntityAnzeige &entityData);
    static void renderPosition(const ImGuiEntityAnzeige &entityData);
    static void renderGrounded(const ImGuiEntityAnzeige &entityData);
    static void renderChild(const ImGuiEntityAnzeige &entityData);

    static void updateFramerateData();
    static void renderFramerateGraph();
    static void renderFramerateStats();
    static void renderFramerateWindow();
#ifdef GAME_DEV_LOD_COLORS
    static void renderChunkLodLegend();
#endif
    static void renderColliderDebugOverlay();
};


#endif //GAME_ENVIROMENT_IMGUIMANAGER_H
