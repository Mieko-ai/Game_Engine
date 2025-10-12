#pragma once
#include <string>
#include <vector>
#include <memory>
#include <map>
#include <utility>

#include "core/Gameloop.h"
#include "core/Shader.h"
#include "core/Window.h"
#include "ecs/Camera.h"
#include "ecs/EntityData.h"
#include "ecs/WorldEntitie.h"
#include "ecs/EntityManager.h"


using namespace ecs;
class BoxenBase;
class Chunk;

class WorldBase {
public:


   WorldBase(WorldEntitie &world, EntityData& entity_data, EntityManager &entity_manager, Window *window);

    virtual ~WorldBase();

    // Muss von abgeleiteten Welten implementiert werden
    virtual void loadWorld() = 0;


   void physik(float delta_time, Entity entity);

    // Update wird jede Tick vom UpdateLoop aufgerufen
    virtual void update(float deltaTime);

    // GameObject-Verwaltung
    void addObject(std::shared_ptr<BoxenBase> obj);
    const std::vector<std::shared_ptr<BoxenBase>>& getObjects() const;

    // Chunk-Handling (optional, aber als Standard vorhanden)
    virtual Chunk* getChunk(int cx, int cz);
    virtual void loadChunk(int cx, int cz);
    virtual void renderChunks();

    virtual void renderAllEntities();   // oder ohne virtual

protected:
    std::map<std::pair<int, int>, Chunk*> chunks;

    WorldEntitie& world;
    EntityData& entity_data;
    EntityManager& entity_manager;


    int entities; // unnötig nur um zu sehen wie viele entity es gib in der welt kann man aber auch mit entitymangager machen
    Shader shader;
    Camera camera;
    std::unique_ptr<Gameloop> updateLoop; // Update-Schleife für diese Welt

    Window* window = nullptr;  // neu
};
