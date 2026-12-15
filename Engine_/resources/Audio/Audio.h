//
// audio.h  –  Deklaration des Audio-Systems
//
#pragma once

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include <glm/vec3.hpp>

#include "miniaudio.h"

// ─────────────────────────────────────────────────────────────
//  Handles
// ─────────────────────────────────────────────────────────────
using SoundID  = std::size_t;
using SoundSet = std::size_t;

constexpr SoundID  INVALID_SOUND_ID  = static_cast<SoundID>(-1);
constexpr SoundSet INVALID_SOUND_SET = static_cast<SoundSet>(-1);

// ═════════════════════════════════════════════════════════════
//  audio  –  statisches Audio-System (miniaudio-basiert)
// ═════════════════════════════════════════════════════════════
class Audio
{
public:
    // ── Lifecycle ───────────────────────────────────────────
    static bool init();
    static void Shutdown();

    // ── SoundSets ───────────────────────────────────────────
    static SoundSet create_sound_set();

    // ── Laden ───────────────────────────────────────────────
    static SoundID load_sound(const std::string& path);
    static SoundID load_sound(const std::string& path, SoundSet set);

    static void unload_sound(SoundID id);
    static void unload_all();

    // ── Wiedergabe (öffentliche API) ───────────────────────
    static bool play_sound(SoundID id, bool loop = false);
    static bool play_sound_at(SoundID id, glm::vec3 pos, bool loop = false);

    static void stop_sound(SoundID id);
    static void stop_all();

    // ── 3-D Listener ────────────────────────────────────────
    static void set_listener_position(glm::vec3 pos);
    static void set_listener_direction(glm::vec3 dir);
    static void set_listener_world_up(glm::vec3 up);

    // ── Lautstärke / Effekte ────────────────────────────────
    static void set_master_volume(float volume);
    static void set_sound_set_volume(SoundSet set, float volume);
    static void set_volume(SoundID id, float volume);
    static void set_pitch(SoundID id, float pitch);
    static void set_pan(SoundID id, float pan);
    static void set_sound_position(SoundID id, glm::vec3 pos);

    // ── Status-Abfragen ─────────────────────────────────────
    static bool is_sound_ready(SoundID id);
    static bool is_sound_playing(SoundID id);
    static bool is_sound_set_ready(SoundSet set);

    static void wait_for_sound_set(SoundSet set);

private:
    // ── Interne Datenstrukturen ─────────────────────────────
    struct SoundData
    {
        ma_sound sound{};
        bool     valid = false;
        SoundSet set   = INVALID_SOUND_SET;
    };

    struct SoundSetData
    {
        ma_sound_group      group{};
        bool                valid = false;
        std::vector<SoundID> soundIds;
    };

    // ── Private Wiedergabe-Helfer ────────────────────────────
    static bool _do_play(SoundID id, bool loop, bool spatial, glm::vec3 pos);
    static void _defer_play(SoundID id, bool loop, bool spatial, glm::vec3 pos);

    static bool _is_ready_nolock(SoundID id);
    static bool _is_set_ready_nolock(SoundSet set);

    // ── Statische Member ─────────────────────────────────────
    static bool       m_initialized;
    static ma_engine   m_engine;
    static std::mutex m_mutex;

    static std::deque<SoundData>    m_sounds;
    static std::deque<SoundSetData> m_soundSets;
};