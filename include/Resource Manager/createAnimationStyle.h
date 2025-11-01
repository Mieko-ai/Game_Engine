//
// Created by Konstantin on 27.10.2025.
//

#pragma once
#include "core/StyleParser.h"
#include "ecs/Components.h"

class createAnimationStyle {
public:
    static ecs::AnimationSet extractAnimationSetFromStyle(const StyleMap &styleMap);
private:
    static bool stringStartsWith(const std::string &full, const std::string &prefix);
    static bool splitOnce(const std::string &text,
                      char delimiter,
                      std::string &leftOut,
                      std::string &rightOut);
};

