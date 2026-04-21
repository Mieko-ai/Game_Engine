#ifndef GAME_ENGINE_TRANSFORMSPARSESET_H
#define GAME_ENGINE_TRANSFORMSPARSESET_H

#include "SparseSet.h"
#include "Ecs/EcsComponents.h"
#include <glm/gtc/quaternion.hpp>

namespace ecs {

    class TransformSparseSet : public SparseSet<Transformation> {
    public:
        TransformSparseSet(SparseSet<Parent>& parent) : parentSparseSet(parent) {}

        Transformation getWorldTransformation(Entity entityId) const {
            return get_WorldTrans(entityId);
        }

        void setWorldTransformation(Entity entityId, const Transformation& worldTransform) {
            if (!parentSparseSet.has(entityId)) {
                // Kein Parent → Weltposition = lokale Position
                this->get(entityId) = worldTransform;
                return;
            }

            Entity parentEntityId = parentSparseSet.get(entityId).parent;

            if (!this->has(parentEntityId)) {
                // Parent existiert nicht (sollte nicht passieren, aber sicher ist sicher)
                this->get(entityId) = worldTransform;
                return;
            }

            // Hole Parent-Welttransformation
            Transformation parentWorldTransform = get_WorldTrans(parentEntityId);

            // Berechne lokale Transformation (inverse Operation von getWorldTransformation)
            Transformation& localTransform = this->get(entityId);

            // Inverse Rotation des Parents
            glm::quat invParentRot = glm::inverse(parentWorldTransform.rotation);

            // Position: (worldPos - parentWorldPos) rotiert mit inverser Parent-Rotation
            glm::vec3 relativePos = worldTransform.position - parentWorldTransform.position;
            localTransform.position = invParentRot * relativePos;

            // Rotation: worldRot * inverse(parentRot)
            localTransform.rotation = worldTransform.rotation * invParentRot;

            // Scale: worldScale / parentScale (komponentenweise Division)
            localTransform.scale = worldTransform.scale / parentWorldTransform.scale;
        }

        // Convenience-Methode für nur Position
        void setWorldPosition(Entity entityId, const glm::vec3& worldPos) {
            Transformation worldTransform = getWorldTransformation(entityId);
            worldTransform.position = worldPos;
            setWorldTransformation(entityId, worldTransform);
        }

        // Setzt den Parent und passt den lokalen Transform an,
        // sodass World-Position, -Rotation und -Scale erhalten bleiben.
        void setParentPreserveWorldTransform(Entity child, Entity newParent) {
            Transformation worldBefore = getWorldTransformation(child);
            parentSparseSet.set(child, Parent{newParent});
            setWorldTransformation(child, worldBefore);
        }

    private:

        Transformation get_WorldTrans(Entity entityId) const {
            Transformation transform = this->get(entityId);

            if (parentSparseSet.has(entityId)) {
                Entity parentEntityId = parentSparseSet.get(entityId).parent;

                if (this->has(parentEntityId)) {
                    Transformation parentWorldTransform = get_WorldTrans(parentEntityId);

                    // Rotiere die lokale Position mit dem Parent-Quaternion
                    glm::vec3 rotatedLocalPos = parentWorldTransform.rotation * transform.position;

                    transform.position = parentWorldTransform.position + rotatedLocalPos;
                    transform.rotation = parentWorldTransform.rotation * transform.rotation;
                    transform.scale = parentWorldTransform.scale * transform.scale;
                }
            }

            return transform;
        }

        SparseSet<Parent>& parentSparseSet;
    };

} // namespace ecs

#endif //GAME_ENGINE_TRANSFORMSPARSESET_H