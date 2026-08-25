#pragma once
#include <flecs.h>
#include <resources/EcsComponents.h>
#include "loading/LoadTypes.h"

class EntityLoader {
public:
    // Bereitet Komponenten-Daten im Hintergrund-Thread vor (kein GPU/Audio-Zugriff).
    LoadResult prepareComponents(LoadRequest request);

    // Schreibt LoadResult in eine flecs-Welt (neues System).
    void commitToWorld(LoadResult result, flecs::world& world);

    // Legacy: schreibt in EcsDatenbank (für WorldBase_old).

    void loadEntityBlocking(LoadRequest request, flecs::world& world);
};
