//
// Created by Konstantin on 27.10.2025.
//

#include "../../include/Resource Manager/createAnimationStyle.h"
#include "core/StyleParser.h"
#include "ecs/Components.h"
// Hilfs-Funktion: checkt ob string mit prefix anfängt
bool createAnimationStyle::stringStartsWith(const std::string &full, const std::string &prefix) {
    if (full.size() < prefix.size()) return false;
    return std::equal(prefix.begin(), prefix.end(), full.begin());
}

// Hilfs-Funktion: split bei erstem Vorkommen von delim
// gibt true zurück wenn delim gefunden wurde
bool createAnimationStyle::splitOnce(const std::string &text,
                      char delimiter,
                      std::string &leftOut,
                      std::string &rightOut) {
    const size_t pos = text.find(delimiter);
    if (pos == std::string::npos) {
        return false;
    }
    leftOut = text.substr(0, pos);
    rightOut = text.substr(pos + 1);
    return true;
}



// Dynamische Variante
ecs::AnimationSet createAnimationStyle::extractAnimationSetFromStyle(const StyleMap &styleMap) {
    ecs::AnimationSet animationSetResult;

    // Wir sammeln erst mal alle "animation.<clipName>.<property>" Einträge.
    // Dafür brauchen wir eine temporäre Struktur.
    //
    // Beispiel:
    // animation.walk.startFrame = 4
    // animation.walk.frameCount = 6
    // animation.walk.fps        = 12
    //
    // Wir packen alles unter "walk".
    struct TempClipData {
        bool hasStartFrame = false;
        bool hasFrameCount = false;
        bool hasFps = false;

        int startFrame = 0;
        int frameCount = 0;
        float fps = 10.0f;
    };

    // clipName -> TempClipData
    std::unordered_map<std::string, TempClipData> tempClips;

    // 1. Über alle Keys in styleMap iterieren
    for (const auto &kv: styleMap) {
        const std::string &fullKey = kv.first; // z.B. "animation.walk.frameCount"

        // Nur Keys, die mit "animation." anfangen, sind interessant
        const std::string prefix = "animation.";
        if (!stringStartsWith(fullKey, prefix)) {
            continue;
        }

        // Rest nach "animation."
        // Beispiel: "walk.frameCount"
        std::string afterPrefix = fullKey.substr(prefix.size());

        // Jetzt splitten in "<clipName>" und "<property>"
        // also "walk" | "frameCount"
        std::string clipName;
        std::string propertyName;
        if (!splitOnce(afterPrefix, '.', clipName, propertyName)) {
            // Kein weiterer Punkt gefunden -> ungültiges Format wie "animation.walk"
            // Ignorieren.
            continue;
        }

        // clipName darf nicht leer sein
        if (clipName.empty()) {
            continue;
        }

        // propertyName könnte sein: startFrame, frameCount, fps
        // Das lesen wir gleich typ-sicher über StyleParser::get<...>()
        TempClipData &clipData = tempClips[clipName];

        if (propertyName == "startFrame") {
            if (auto val = StyleParser::get<int>(styleMap, fullKey)) {
                clipData.startFrame = *val;
                clipData.hasStartFrame = true;
            }
        } else if (propertyName == "frameCount") {
            if (auto val = StyleParser::get<int>(styleMap, fullKey)) {
                clipData.frameCount = *val;
                clipData.hasFrameCount = true;
            }
        } else if (propertyName == "fps") {
            if (auto val = StyleParser::get<int>(styleMap, fullKey)) {
                clipData.fps = static_cast<float>(*val);
                clipData.hasFps = true;
            }
        } else {
            // Unbekanntes Property -> ignorieren einfach
            // z.B. "animation.walk.loop" könntest du später hier noch supporten
        }
    }

    // 2. Jetzt tempClips in echte AnimationClips umwandeln
    for (auto &clipPair: tempClips) {
        const std::string &clipName = clipPair.first;
        const TempClipData &data = clipPair.second;

        // Wir brauchen mindestens startFrame, frameCount, fps
        // frameCount muss >0 sein, sonst nutzlos.
        if (!data.hasStartFrame || !data.hasFrameCount || !data.hasFps) {
            // unvollständige Definition -> skip
            continue;
        }
        if (data.frameCount <= 0) {
            continue;
        }

        ecs::AnimationClip finalClip;
        finalClip.startFrameIndex = data.startFrame;
        finalClip.frameCount = data.frameCount;
        finalClip.framesPerSecond = data.fps;

        animationSetResult.clips[clipName] = finalClip;

        // Default-Clip, falls noch keiner gesetzt wurde
        if (animationSetResult.defaultClipName.empty()) {
            animationSetResult.defaultClipName = clipName;
        }
    }

    return animationSetResult;
}
