//
// audio.h  –  Einfaches, thread-sicheres Audio-System (miniaudio)
//

#pragma once
#ifndef GAME_ENGINE_AUDIO_H
#define GAME_ENGINE_AUDIO_H

#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "glm/vec3.hpp"
#include "miniaudio.h"

// ─────────────────────────────────────────────────────────────
//  Typen
// ─────────────────────────────────────────────────────────────
using SoundID  = uint32_t;
using SoundSet = uint32_t;

inline constexpr SoundID  INVALID_SOUND_ID  = UINT32_MAX;
inline constexpr SoundSet INVALID_SOUND_SET = UINT32_MAX;

// ─────────────────────────────────────────────────────────────
//  audio
// ─────────────────────────────────────────────────────────────
class audio {
public:
    // ── Lifecycle ────────────────────────────────────────────
    static bool init();
    static void Shutdown();

    // ── SoundSets (Gruppen / Kanäle) ─────────────────────────
    /// Erstellt eine neue SoundSet-Gruppe. Gibt INVALID_SOUND_SET bei Fehler zurück.
    static SoundSet create_sound_set();

    // ── Laden ─────────────────────────────────────────────────
    /// Lädt einen Sound asynchron (ohne Gruppe).
    /// Gibt INVALID_SOUND_ID bei Fehler zurück.
    static SoundID load_sound(const std::string& path);

    /// Lädt einen Sound asynchron und weist ihn einer SoundSet-Gruppe zu.
    static SoundID load_sound(const std::string& path, SoundSet set);

    /// Entlädt einen einzelnen Sound (ID bleibt reserviert / „Tombstone").
    static void unload_sound(SoundID id);

    /// Entlädt alle Sounds und SoundSets.
    static void unload_all();

    // ── Wiedergabe ────────────────────────────────────────────
    /// Spielt einen Sound ab. Falls der Sound noch lädt, wird automatisch
    /// gewartet und sobald er fertig ist abgespielt (non-blocking für den Aufrufer).
    static bool play_sound(SoundID id, bool loop = false);

    /// Wie play_sound, aber mit 3-D-Position.
    static bool play_sound_at(SoundID id, glm::vec3 pos, bool loop = false);

    /// Stoppt einen laufenden Sound.
    static void stop_sound(SoundID id);

    /// Stoppt alle laufenden Sounds.
    static void stop_all();

    // ── 3-D Listener ──────────────────────────────────────────
    static void set_listener_position(glm::vec3 pos);
    static void set_listener_direction(glm::vec3 dir);
    static void set_listener_world_up(glm::vec3 up);

    // ── Lautstärke / Effekte ──────────────────────────────────
    /// Master-Lautstärke (0.0 – 1.0+)
    static void set_master_volume(float volume);

    /// Lautstärke einer ganzen SoundSet-Gruppe
    static void set_sound_set_volume(SoundSet set, float volume);

    static void set_volume(SoundID id, float volume);
    static void set_pitch(SoundID id, float pitch);
    static void set_pan(SoundID id, float pan);

    /// Setzt die 3-D-Position eines bereits laufenden Sounds
    static void set_sound_position(SoundID id, glm::vec3 pos);

    // ── Status-Abfragen ───────────────────────────────────────
    static bool is_sound_ready(SoundID id);
    static bool is_sound_playing(SoundID id);

    /// True, wenn alle Sounds des SoundSets vollständig geladen sind.
    static bool is_sound_set_ready(SoundSet set);

    /// Blockiert den aufrufenden Thread, bis alle Sounds des SoundSets geladen sind.
    /// Sinnvoll z. B. vor dem Start einer Szene.
    static void wait_for_sound_set(SoundSet set);

private:
    // ── Interne Datenstrukturen ───────────────────────────────
    struct SoundData {
        ma_sound sound;
        SoundSet set   = INVALID_SOUND_SET;
        bool     valid = false;
    };

    struct SoundSetData {
        ma_sound_group       group;
        std::vector<SoundID> soundIds;
        bool                 valid = false;
    };

    // ── Interne Hilfsmethoden ─────────────────────────────────

    /// Spielt sofort ab – Mutex muss NICHT gehalten werden (nimmt selbst Lock).
    static bool _do_play(SoundID id, bool loop, bool spatial, glm::vec3 pos);

    /// Startet einen detached Thread der wartet und dann _do_play aufruft.
    static void _defer_play(SoundID id, bool loop, bool spatial, glm::vec3 pos);

    /// Hilfsmethoden – Mutex muss bereits vom Aufrufer gehalten werden.
    static bool _is_ready_nolock    (SoundID  id);
    static bool _is_set_ready_nolock(SoundSet set);

    // ── Statische Member ─────────────────────────────────────
    static bool                        m_initialized;
    static ma_engine                   m_engine;
    static std::mutex                  m_mutex;
    static std::deque<SoundData>       m_sounds;
    static std::deque<SoundSetData>    m_soundSets;
};

#endif // GAME_ENGINE_AUDIO_H