#pragma once
#include <flecs.h>
#include "Ecs/EcsDatenbank.h"
#include "loading/LoadTypes.h"

class EntityLoader {
public:
    // Bereitet Komponenten-Daten im Hintergrund-Thread vor (kein GPU/Audio-Zugriff).
    LoadResult prepareComponents(LoadRequest request);

    // Schreibt LoadResult in eine flecs-Welt (neues System).
    void commitToWorld(LoadResult result, flecs::world& world);

    // Legacy: schreibt in EcsDatenbank (für WorldBase_old).
    void commitToWorld(LoadResult result, ecs::EcsDatenbank& ecs_datenbank);

    void loadEntityBlocking(LoadRequest request, flecs::world& world);
    void loadEntityBlocking(LoadRequest request, ecs::EcsDatenbank& world_entities);
};
