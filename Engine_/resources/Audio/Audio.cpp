//
// audio.cpp  –  Implementierung des Audio-Systems
//

#include <resources/Audio/Audio.h>

#include <algorithm>   // std::remove
#include <cassert>
#include <chrono>
#include <mutex>
#include <thread>

#include "miniaudio.h"


// ─────────────────────────────────────────────────────────────
//  Compatibility-Shim (einmalig, vor jeder Verwendung)
//  Wird benötigt falls miniaudio < 0.11.15 verwendet wird.
// ─────────────────────────────────────────────────────────────
static inline ma_bool32 ma_sound_is_ready(ma_sound* pSound)
{
    ma_uint64 len = 0;
    return (ma_sound_get_length_in_pcm_frames(pSound, &len) == MA_SUCCESS)
           ? MA_TRUE : MA_FALSE;
}

// ─────────────────────────────────────────────────────────────
//  Statische Member
// ─────────────────────────────────────────────────────────────
bool                            Audio::m_initialized = false;
ma_engine                       Audio::m_engine;
std::mutex                      Audio::m_mutex;
std::deque<Audio::SoundData>    Audio::m_sounds;
std::deque<Audio::SoundSetData> Audio::m_soundSets;

// ═════════════════════════════════════════════════════════════
//  Lifecycle
// ═════════════════════════════════════════════════════════════

bool Audio::init()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_initialized) return true;

    ma_engine_config cfg = ma_engine_config_init();
    if (ma_engine_init(&cfg, &m_engine) != MA_SUCCESS)
        return false;

    m_initialized = true;
    return true;
}

void Audio::Shutdown()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (!m_initialized) return;

    for (auto& sd : m_sounds)
        if (sd.valid) { ma_sound_uninit(&sd.sound); sd.valid = false; }
    m_sounds.clear();

    for (auto& ss : m_soundSets)
        if (ss.valid) { ma_sound_group_uninit(&ss.group); ss.valid = false; }
    m_soundSets.clear();

    ma_engine_uninit(&m_engine);
    m_initialized = false;
}

// ═════════════════════════════════════════════════════════════
//  SoundSets
// ═════════════════════════════════════════════════════════════

SoundSet Audio::create_sound_set()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    assert(m_initialized && "audio::init() muss zuerst aufgerufen werden");

    SoundSet id = static_cast<SoundSet>(m_soundSets.size());
    m_soundSets.emplace_back();
    SoundSetData& ss = m_soundSets.back();

    if (ma_sound_group_init(&m_engine, 0, NULL, &ss.group) != MA_SUCCESS) {
        m_soundSets.pop_back();
        return INVALID_SOUND_SET;
    }

    ma_sound_group_set_volume(&ss.group, 1.0f);
    ss.valid = true;
    return id;
}

// ═════════════════════════════════════════════════════════════
//  Laden
// ═════════════════════════════════════════════════════════════

SoundID Audio::load_sound(const std::string& path)
{
    return load_sound(path, INVALID_SOUND_SET);
}

SoundID Audio::load_sound(const std::string& path, SoundSet set)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    assert(m_initialized && "audio::init() muss zuerst aufgerufen werden");

    ma_sound_group* group = nullptr;
    if (set != INVALID_SOUND_SET && set < m_soundSets.size() && m_soundSets[set].valid)
        group = &m_soundSets[set].group;

    SoundID id = static_cast<SoundID>(m_sounds.size());
    m_sounds.emplace_back();
    SoundData& sd = m_sounds.back();
    sd.set = set;

    ma_uint32 flags = MA_SOUND_FLAG_ASYNC | MA_SOUND_FLAG_NO_SPATIALIZATION;

    if (ma_sound_init_from_file(&m_engine, path.c_str(), flags, group, NULL, &sd.sound)
            != MA_SUCCESS) {
        m_sounds.pop_back();
        return INVALID_SOUND_ID;
    }

    sd.valid = true;

    if (set != INVALID_SOUND_SET && set < m_soundSets.size() && m_soundSets[set].valid)
        m_soundSets[set].soundIds.push_back(id);

    return id;
}

void Audio::unload_sound(SoundID id)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size()) return;

    SoundData& sd = m_sounds[id];
    if (!sd.valid) return;

    ma_sound_uninit(&sd.sound);
    sd.valid = false;

    if (sd.set != INVALID_SOUND_SET && sd.set < m_soundSets.size()) {
        auto& ids = m_soundSets[sd.set].soundIds;
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
    }
}

void Audio::unload_all()
{
    std::lock_guard<std::mutex> lock(m_mutex);

    for (auto& sd : m_sounds)
        if (sd.valid) { ma_sound_uninit(&sd.sound); sd.valid = false; }
    m_sounds.clear();

    for (auto& ss : m_soundSets)
        if (ss.valid) { ma_sound_group_uninit(&ss.group); ss.valid = false; }
    m_soundSets.clear();
}

// ═════════════════════════════════════════════════════════════
//  Private Wiedergabe-Helfer
// ═════════════════════════════════════════════════════════════

/// Spielt den Sound sofort ab (nimmt selbst den Mutex).
/// Gibt true zurück wenn der Sound bereits fertig geladen und gestartet wurde.
/// Gibt false zurück wenn er noch nicht fertig ist.
bool Audio::_do_play(SoundID id, bool loop, bool spatial, glm::vec3 pos)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;

    ma_sound& s = m_sounds[id].sound;
    if (!ma_sound_is_ready(&s)) return false;   // noch nicht fertig

    if (spatial) {
        ma_sound_set_spatialization_enabled(&s, MA_TRUE);
        ma_sound_set_position(&s, pos.x, pos.y, pos.z);
    } else {
        ma_sound_set_spatialization_enabled(&s, MA_FALSE);
    }

    ma_sound_set_looping(&s, loop ? MA_TRUE : MA_FALSE);
    ma_sound_seek_to_pcm_frame(&s, 0);
    return ma_sound_start(&s) == MA_SUCCESS;
}

/// Startet einen detached Watcher-Thread:
/// Wartet bis der Sound fertig geladen ist, spielt ihn dann automatisch ab.
void Audio::_defer_play(SoundID id, bool loop, bool spatial, glm::vec3 pos)
{
    std::thread([id, loop, spatial, pos]()
    {
        // Pollen bis der Sound bereit ist (5 ms Intervall = vernachlässigbar)
        while (!Audio::is_sound_ready(id))
            std::this_thread::sleep_for(std::chrono::milliseconds(5));

        Audio::_do_play(id, loop, spatial, pos);
    }).detach();
}

// ═════════════════════════════════════════════════════════════
//  Wiedergabe  (öffentliche API)
// ═════════════════════════════════════════════════════════════

bool Audio::play_sound(SoundID id, bool loop)
{
    // Sofort prüfen ob der Sound gültig ist (schneller Fail-Check ohne Warten)
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    }

    // Versuche sofort zu spielen; falls noch nicht fertig → defer
    if (!_do_play(id, loop, false, {})) {
        _defer_play(id, loop, false, {});
    }
    return true;
}

bool Audio::play_sound_at(SoundID id, glm::vec3 pos, bool loop)
{
    {
        std::lock_guard<std::mutex> lock(m_mutex);
        if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    }

    if (!_do_play(id, loop, true, pos)) {
        _defer_play(id, loop, true, pos);
    }
    return true;
}

void Audio::stop_sound(SoundID id)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_stop(&m_sounds[id].sound);
}

void Audio::stop_all()
{
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& sd : m_sounds)
        if (sd.valid) ma_sound_stop(&sd.sound);
}

// ═════════════════════════════════════════════════════════════
//  3-D Listener
// ═════════════════════════════════════════════════════════════

void Audio::set_listener_position(glm::vec3 pos) {
    ma_engine_listener_set_position(&m_engine, 0, pos.x, pos.y, pos.z);
}

void Audio::set_listener_direction(glm::vec3 dir) {
    ma_engine_listener_set_direction(&m_engine, 0, dir.x, dir.y, dir.z);
}

void Audio::set_listener_world_up(glm::vec3 up) {
    ma_engine_listener_set_world_up(&m_engine, 0, up.x, up.y, up.z);
}

// ═════════════════════════════════════════════════════════════
//  Lautstärke / Effekte
// ═════════════════════════════════════════════════════════════

void Audio::set_master_volume(float volume) {
    ma_engine_set_volume(&m_engine, volume);
}

void Audio::set_sound_set_volume(SoundSet set, float volume) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (set >= m_soundSets.size() || !m_soundSets[set].valid) return;
    ma_sound_group_set_volume(&m_soundSets[set].group, volume);
}

void Audio::set_volume(SoundID id, float volume) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_volume(&m_sounds[id].sound, volume);
}

void Audio::set_pitch(SoundID id, float pitch) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_pitch(&m_sounds[id].sound, pitch);
}

void Audio::set_pan(SoundID id, float pan) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_pan(&m_sounds[id].sound, pan);
}

void Audio::set_sound_position(SoundID id, glm::vec3 pos) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_position(&m_sounds[id].sound, pos.x, pos.y, pos.z);
}

// ═════════════════════════════════════════════════════════════
//  Status-Abfragen
// ═════════════════════════════════════════════════════════════

bool Audio::_is_ready_nolock(SoundID id)
{
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    return ma_sound_is_ready(&m_sounds[id].sound) == MA_TRUE;
}

bool Audio::_is_set_ready_nolock(SoundSet set)
{
    if (set >= m_soundSets.size() || !m_soundSets[set].valid) return false;
    for (SoundID id : m_soundSets[set].soundIds)
        if (!_is_ready_nolock(id)) return false;
    return true;
}

bool Audio::is_sound_ready(SoundID id)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return _is_ready_nolock(id);
}

bool Audio::is_sound_playing(SoundID id)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    return ma_sound_is_playing(&m_sounds[id].sound) == MA_TRUE;
}

bool Audio::is_sound_set_ready(SoundSet set)
{
    std::lock_guard<std::mutex> lock(m_mutex);
    return _is_set_ready_nolock(set);
}

void Audio::wait_for_sound_set(SoundSet set)
{
    while (!is_sound_set_ready(set))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
}