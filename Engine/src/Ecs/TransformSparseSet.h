//
// Created by Konstantin on 13.01.2026.
//

#ifndef GAME_ENGINE_TRANSFORMSPARSESET_H
#define GAME_ENGINE_TRANSFORMSPARSESET_H

#include "SparseSet.h"

namespace ecs {

    /**
     * TransformSparseSet erweitert das normale SparseSet für Transformations-Komponenten.
     * WICHTIG: Die Klasse muss im namespace ecs stehen, damit sie die Typen Entity,
     * Transformation und Parent ohne Präfix findet und vom System erkannt wird.
     */
    class TransformSparseSet : public SparseSet<Transformation> {
    public:
        // Konstruktor: Benötigt Zugriff auf das SparseSet der Parent-Komponenten
        TransformSparseSet(SparseSet<Parent>& parent) : parentSparseSet(parent) {}

        // Public API: Liefert die berechnete Welt-Transformation eines Entities
        Transformation getWorldTransformation(Entity entityId) const {
            return get_WorldTrans(entityId);
        }


    private:
        Transformation get_WorldTrans(Entity entityId) const{
            // 1. Lokale Transformation holen (Nutze this->get wegen Template-Vererbung)
            Transformation transform = this->get(entityId);

            // 2. Prüfen, ob ein Parent existiert
            if (parentSparseSet.has(entityId)) {
                Entity parentEntityId = parentSparseSet.get(entityId).parent;

                // 3. Rekursion: Transformation des Parents berechnen
                // Wir prüfen mit this->has, ob der Parent überhaupt eine Transformation hat
                if (this->has(parentEntityId)) {
                    Transformation parentWorldTransform = get_WorldTrans(parentEntityId);

                    // 4. Hierarchische Kombination (Positionen addieren)
                    transform.position = parentWorldTransform.position + transform.position;

                    // Falls du später Rotation/Scale einbaust:
                    // transform.rotation = parentWorldTransform.rotation * transform.rotation;
                }
            }

            return transform;
        }

        SparseSet<Parent>& parentSparseSet;
    };

} // namespace ecs

#endif //GAME_ENGINE_TRANSFORMSPARSESET_H
