//
// Created by Konstantin on 14.09.2025.
//

#include "Ecs/CreateEntity.h"


#include "core/StyleParser.h"
#include "ecs/EcsDatenbank.h"
#include "Resources/TextureManager.h"

#include "magic_enum.hpp"


using namespace ecs;








// Wandelt entweder float oder int in float um, wenn vorhanden
bool CreateEntity::readFloatOrIntAsFloat(const StyleMap& styleMap,
                                             const std::string& keyName,
                                             float& outValue) {
    // Erst versuchen als float zu lesen
    if (auto valueAsFloat = StyleParser::get<float>(styleMap, keyName)) {
        outValue = *valueAsFloat;
        return true;
    }
    // Dann als int versuchen
    if (auto valueAsInt = StyleParser::get<int>(styleMap, keyName)) {
        outValue = static_cast<float>(*valueAsInt);
        return true;
    }
    // nichts gefunden
    return false;
}

glm::vec3 CreateEntity::extractScaleFromStyle(const StyleMap &styleMap, float value) {
    // Schritt 0: Standard = (1,1,1)
    glm::vec3 finalScale(value);

    // Schritt 1: globalen uniformen Scale lesen ("scale")
    // Beispiel in .style:
    // scale = 2
    // -> finalScale = (2,2,2)
    float uniformScaleValue = 1.0f;
    if (readFloatOrIntAsFloat(styleMap, "scale", uniformScaleValue)) {
        finalScale = glm::vec3(uniformScaleValue);
    }

    // Schritt 2: einzelne Achsen überschreiben, wenn vorhanden
    // scale.x
    float axisValue = 0.0f;
    if (readFloatOrIntAsFloat(styleMap, "scale.x", axisValue)) {
        finalScale.x = axisValue;
    }
    // scale.y
    if (readFloatOrIntAsFloat(styleMap, "scale.y", axisValue)) {
        finalScale.y = axisValue;
    }
    // scale.z
    if (readFloatOrIntAsFloat(styleMap, "scale.z", axisValue)) {
        finalScale.z = axisValue;
    }

    // Ergebnis zurückgeben
    return finalScale;
}

// Hilfs-Funktion: checkt ob string mit prefix anfängt
bool CreateEntity::stringStartsWith(const std::string &full, const std::string &prefix) {
    if (full.size() < prefix.size()) return false;
    return std::equal(prefix.begin(), prefix.end(), full.begin());
}

// Hilfs-Funktion: split bei erstem Vorkommen von delim
// gibt true zurück wenn delim gefunden wurde
bool CreateEntity::splitOnce(const std::string &text,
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
ecs::AnimationSet CreateEntity::extractAnimationSetFromStyle(const StyleMap &styleMap) {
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



StylesheetResourses CreateEntity::createEntityFromStyle(const std::string &stylePath) {
        StylesheetResourses res;
        StyleMap st = StyleParser::parseFile(stylePath);


        // Mesh wählen
        if (auto meshName = StyleParser::get<std::string>(st, "mesh")) {
            res.meshname = meshName.value();
        }

        //    std::cout << "hello" << std::endl;
        if (auto shaderID = StyleParser::get<std::string>(st, "shader")) {

            // std::string -> ShaderType
            auto shaderTypeOpt = magic_enum::enum_cast<ShaderType>(shaderID.value());
            //  printf("ShaderType: %d\n", shaderTypeOpt.value_or(ShaderType::NONE)); // -> 1 (ShaderType::ENTITY_SHADER = 1,
            res.shaderID = shaderTypeOpt.value_or(ShaderType::NONE);

        }

        //Textur laden:
        std::string texturePath;
        int height, width;
        int frameCount;

        if (auto texPath = StyleParser::get<std::string>(st, "texturePath")) {
            texturePath = texPath.value();
        }
        if (auto texHeight = StyleParser::get<int>(st, "textureHeight")) {
            height = texHeight.value();
        }
        if (auto texWidth = StyleParser::get<int>(st, "textureWidth")) {
            width = texWidth.value();
        }
        if (auto texFrameCount = StyleParser::get<int>(st, "textureFrameCount")) {
            frameCount = texFrameCount.value();
        }
        if (!texturePath.empty() && width > 0 && height > 0 && frameCount > 0) {
            // Alles okay → Methode ausführen
            res.texture_handle = TextureManager::enqueueLoadRequest(texturePath, width, height, frameCount);
        } else {
            // Fehlerfall → Fehlermeldung oder Exception
            std::cerr << "Fehler: Ungültige Texturparameter! "
                    << "(Pfad='" << texturePath << "', "
                    << "Breite=" << width << ", "
                    << "Höhe=" << height << ", "
                    << "Frames=" << frameCount << ")\n";
            throw std::runtime_error("Ungültige Texturparameter übergeben.");
        }



        // Größe/Scale
        // Größe/Scale
        if (auto sizeF = StyleParser::get<float>(st, "size")) {
            res.scale= extractScaleFromStyle(st, sizeF.value());
        } else if (auto sizeI = StyleParser::get<int>(st, "size")) {
            res.scale = extractScaleFromStyle(st, (static_cast<float>(*sizeI)));

        }



        // Material/Farbe
        if (auto col = StyleParser::get<ColorRGBA8>(st, "color")) {
            // Beispiel: in Material/Uniform ablegen
            glm::vec4 rgba = glm::vec4(col->r / 255.0f, col->g / 255.0f, col->b / 255.0f, col->a / 255.0f);
            res.color = rgba;
        }

        // Optional: Name/Flags
        if (auto n = StyleParser::get<std::string>(st, "group")) {
            res.group = n.value();
        }



        if (auto texturUse = StyleParser::get<bool>(st, "useTexture")) {
            res.useTexture = texturUse.value();
        }
        /*
    if(auto dbl = StyleParser::get<bool>(st, "doubleSided")){
        world.renderFlags.emplace(id, RenderFlags{ .doubleSided = *dbl });
    }
    if(auto opF = StyleParser::get<float>(st, "opacity")){
        world.materials.emplace(id, Material{ .opacity = *opF });
    }
    */


        res.animationSet = extractAnimationSetFromStyle(st);

        return res;
    }