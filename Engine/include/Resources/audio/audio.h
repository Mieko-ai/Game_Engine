//
// Created by Konstantin on 12.03.2026.
//

#ifndef GAME_ENGINE_AUDIO_H
#define GAME_ENGINE_AUDIO_H
#include <string>
#include <vector>

#include "glm/vec3.hpp"


class audio {
public:
    static void init();

    static void unInit();

    static void play_sound(int id);
    static void play_sound(int id, glm::vec3 pos);
    static void play_sound(int id, std::string);


    static void load_sound();

    static  void unload_sound();

    static void set_volume(float volume);

    static void set_volume_sound(int sound, float volume);
    static void set_pitch_sound(int sound, float pitch);
    static void set_pan_sound(int sound, float pan);

    static bool is_sound_playing(int id);
    static bool is_sound_ready(int id);


private:

    std::vector<int> allSounds;
};


#endif //GAME_ENGINE_AUDIO_H
