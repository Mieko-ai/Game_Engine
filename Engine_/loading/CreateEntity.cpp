#include "loading/CreateEntity.h"
#include "loading/Loaderloop.h"

// ── Neues Flecs-API ──────────────────────────────────────────────────────────

flecs::entity CreateEntity::load(flecs::world& world, const std::string& assetPath) {
    flecs::entity entity = world.entity();
    LoadRequest req;
    req.entityId  = static_cast<Entity>(entity.id());
    req.style_tag = assetPath;
    Loaderloop::enqueue_request(req);
    return entity;
}

flecs::entity CreateEntity::load(flecs::world& world, const std::string& assetPath, glm::vec3 position, std::string name) {
    flecs::entity entity = world.entity(name.c_str());
    LoadRequest req;
    req.entityId  = static_cast<Entity>(entity.id());
    req.style_tag = assetPath;
    req.pos       = position;
    Loaderloop::enqueue_request(req);
    return entity;
}

void CreateEntity::loadScene(flecs::world& world, const std::string& sceneFile) {
    LoadRequest req;
    req.szene_File = sceneFile;
    Loaderloop::enqueue_request(req);
}

// ── Legacy-API ───────────────────────────────────────────────────────────────



void CreateEntity::loadScene(const std::string& sceneFile) {
    LoadRequest req;
    req.szene_File = sceneFile;
    Loaderloop::enqueue_request(req);
}

void CreateEntity::loadEntity_withStyleTag(Entity entity, const std::string& style_tag, glm::vec3 position) {
    LoadRequest req;
    req.entityId  = entity;
    req.style_tag = style_tag;
    req.pos       = position;
    Loaderloop::enqueue_request(req);
}

void CreateEntity::loadEntity_withStyleTag(Entity entity, const std::string& style_tag) {
    LoadRequest req;
    req.entityId  = entity;
    req.style_tag = style_tag;
    Loaderloop::enqueue_request(req);
}
