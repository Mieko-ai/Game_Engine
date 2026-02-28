//
// Created by Konstantin on 14.09.2025.
//

#ifndef GAME_ENVIROMENT_CREATEENTITY_H
#define GAME_ENVIROMENT_CREATEENTITY_H
#include "../Engine/src/Resources/EntityLoadComonents.h"
#include "ecs/EcsDatenbank.h"
#include "../Engine/src/ecs/EntityLoader.h"
#include "core/Loaderloop.h"
#include "core/StyleParser.h"

class CreateEntity {
public:

    static void configureEntityAndLoad(std::string szene_file) {

        LoadRequest req;
        req.optionSheet_File = szene_file;

        Loaderloop::enqueue_request(req);

    }

    static void configureEntityandCreate(Entity entity, std::string option_sheet) {
        LoadRequest req;

        req.entityId = entity;
        req.optionSheet_File = option_sheet;

        Loaderloop::enqueue_request(req);
    }

    static StylesheetResourses loadStyleFromSheet(const std::string &stylePath);



private:
    static bool readFloatOrIntAsFloat(const StyleMap &styleMap, const std::string &keyName, float &outValue);

    static bool stringStartsWith(const std::string &full, const std::string &prefix);

    static bool splitOnce(const std::string &text, char delimiter, std::string &leftOut, std::string &rightOut);

    static ecs::AnimationSet extractAnimationSetFromStyle(const StyleMap &styleMap);

    OptionsheetRessourses loadOptionsFromSheet(const std::string &stylePath);

    static glm::vec3 extractScaleFromStyle(const StyleMap &styleMap, float value);
};


#endif //GAME_ENVIROMENT_CREATEENTITY_H
