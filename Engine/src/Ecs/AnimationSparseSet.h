#pragma once
#include <functional>
#include <unordered_map>
#include <vector>
#include <utility>

#include "SparseSet.h"
#include "Ecs/EcsComponents.h"

class AnimationSparseSet : public ecs::SparseSet<ecs::AnimationSet> {
public:
    // Spielt clipName ab und registriert callback — wird einmalig gefeuert wenn der Clip endet.
    // Death hat höchste Priorität: ein laufender Death-Callback kann nicht überschrieben werden.
    void onAnimationFinished(Entity entity, const std::string& clipName,
                             std::function<void(Entity)> callback) {
        if (!this->has(entity)) return;
        auto& anim = this->get(entity);
        if (anim.clips.find(clipName) == anim.clips.end()) return;

        // Bereits laufenden Death-Callback nicht überschreiben
        auto it = callbacks_.find(entity);
        if (it != callbacks_.end() && it->second.clipName == "death") return;

        anim.currentClipName = clipName;
        anim.currentTime = 0.0f;
        callbacks_[entity] = ecs::AnimationCallback{ clipName, std::move(callback) };
    }

    // True wenn gerade der Death-Callback aktiv ist.
    bool isDeathActive(Entity entity) const {
        auto it = callbacks_.find(entity);
        return it != callbacks_.end() && it->second.clipName == "death";
    }

    // Gibt true zurück wenn der Clip für entity existiert.
    bool hasClip(Entity entity, const std::string& clipName) const {
        if (!this->has(entity)) return false;
        const auto& anim = this->get(entity);
        return anim.clips.find(clipName) != anim.clips.end();
    }

    // Prüft ob für entity ein Callback auf finishedClip wartet.
    // Falls ja: wird in out eingereiht und aus der Map entfernt.
    // Aufruf in updateAllAnimationsAndApply nach Ende einer One-Shot-Animation.
    void fireCallbackIfFinished(Entity entity, const std::string& finishedClip,
                                std::vector<std::pair<Entity, std::function<void(Entity)>>>& out) {
        auto it = callbacks_.find(entity);
        if (it == callbacks_.end()) return;
        if (it->second.clipName != finishedClip) return;
        out.emplace_back(entity, std::move(it->second.onFinished));
        callbacks_.erase(it);
    }

    // Gibt true zurück wenn gerade ein One-Shot-Callback für entity aktiv ist.
    bool hasActiveCallback(Entity entity) const {
        return callbacks_.find(entity) != callbacks_.end();
    }

    // Setzt die Loop-Animation (niedrige Priorität).
    // Falls kein One-Shot aktiv: sofort wechseln.
    // Falls interruptible One-Shot aktiv: sofort unterbrechen (Sound läuft weiter).
    // Falls normaler One-Shot aktiv: nur defaultClipName aktualisieren.
    void setLoop(Entity entity, const std::string& clipName) {
        if (!this->has(entity)) return;
        auto& anim = this->get(entity);
        anim.defaultClipName = clipName;
        if (!hasActiveCallback(entity)) {
            if (anim.currentClipName != clipName) {
                anim.currentClipName = clipName;
                anim.currentTime = 0.0f;
            }
        } else {
            auto clipIt = anim.clips.find(anim.currentClipName);
            if (clipIt != anim.clips.end() && clipIt->second.isInterruptible) {
                callbacks_.erase(entity);  // Callback entfernen, kein onFinished
                anim.currentClipName = clipName;
                anim.currentTime = 0.0f;
                // Sound wird in WorldBase NICHT gestoppt — läuft unabhängig weiter
            }
        }
    }

    // Spielt einen One-Shot ab (hohe Priorität).
    // Unterbricht andere One-Shots (außer death).
    // Nach Ende: automatisch zurück zu defaultClipName.
    // Gibt false zurück wenn der Clip nicht existiert oder death aktiv ist.
    bool playOneShot(Entity entity, const std::string& clipName,
                     std::function<void(Entity)> onDone = {}) {
        if (!this->has(entity)) return false;
        if (isDeathActive(entity)) return false;
        auto& anim = this->get(entity);
        if (anim.clips.find(clipName) == anim.clips.end()) return false;
        anim.currentClipName = clipName;
        anim.currentTime = 0.0f;
        callbacks_[entity] = { clipName, onDone ? std::move(onDone) : [](Entity){} };
        return true;
    }

    // Entfernt Callback für entity — aufzurufen in EcsDatenbank::destroyEntity.
    void removeCallbackFor(Entity entity) {
        callbacks_.erase(entity);
    }

private:
    std::unordered_map<Entity, ecs::AnimationCallback> callbacks_;
};
