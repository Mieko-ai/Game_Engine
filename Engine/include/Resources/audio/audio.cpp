//
// audio.cpp  –  Implementierung des Audio-Systems
//

#include "audio.h"

#include <algorithm>  // std::remove
#include <cassert>
#include <chrono>
#include <thread>

// ─────────────────────────────────────────────────────────────
//  Statische Member
// ─────────────────────────────────────────────────────────────
bool                     audio::m_initialized = false;
ma_engine                audio::m_engine;
std::mutex               audio::m_mutex;
std::deque<audio::SoundData>    audio::m_sounds;
std::deque<audio::SoundSetData> audio::m_soundSets;

// ═════════════════════════════════════════════════════════════
//  Lifecycle
// ═════════════════════════════════════════════════════════════

bool audio::init() {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (m_initialized) return true;

    ma_engine_config cfg = ma_engine_config_init();
    // Hier können weitere Engine-Parameter gesetzt werden,
    // z. B. cfg.sampleRate = 48000;

    if (ma_engine_init(&cfg, &m_engine) != MA_SUCCESS)
        return false;

    m_initialized = true;
    return true;
}

void audio::unInit() {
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

SoundSet audio::create_sound_set() {
    std::lock_guard<std::mutex> lock(m_mutex);
    assert(m_initialized && "audio::init() muss zuerst aufgerufen werden");

    // std::deque garantiert stabile Adressen bei emplace_back
    SoundSet id = static_cast<SoundSet>(m_soundSets.size());
    m_soundSets.emplace_back();
    SoundSetData& ss = m_soundSets.back();

    // Gruppe wird direkt unter der Master-Engine eingehängt (parent = NULL)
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

SoundID audio::load_sound(const std::string& path) {
    return load_sound(path, INVALID_SOUND_SET);
}

SoundID audio::load_sound(const std::string& path, SoundSet set) {
    std::lock_guard<std::mutex> lock(m_mutex);
    assert(m_initialized && "audio::init() muss zuerst aufgerufen werden");

    // Ziel-Gruppe ermitteln (nullptr = Engine-Master-Gruppe)
    ma_sound_group* group = nullptr;
    if (set != INVALID_SOUND_SET && set < m_soundSets.size() && m_soundSets[set].valid)
        group = &m_soundSets[set].group;

    // Slot reservieren (vor dem Init, damit die ID stabil ist)
    SoundID id = static_cast<SoundID>(m_sounds.size());
    m_sounds.emplace_back();
    SoundData& sd = m_sounds.back();
    sd.set = set;

    // MA_SOUND_FLAG_ASYNC       → Laden auf miniaudio-Background-Thread
    // MA_SOUND_FLAG_NO_SPATIALIZATION → Standard: kein 3-D, aktivierbar per play_sound_at()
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

void audio::unload_sound(SoundID id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size()) return;

    SoundData& sd = m_sounds[id];
    if (!sd.valid) return;

    ma_sound_uninit(&sd.sound);
    sd.valid = false;

    // Eintrag aus der SoundSet-Tracking-Liste entfernen
    if (sd.set != INVALID_SOUND_SET && sd.set < m_soundSets.size()) {
        auto& ids = m_soundSets[sd.set].soundIds;
        ids.erase(std::remove(ids.begin(), ids.end(), id), ids.end());
    }
}

void audio::unload_all() {
    std::lock_guard<std::mutex> lock(m_mutex);

    for (auto& sd : m_sounds)
        if (sd.valid) { ma_sound_uninit(&sd.sound); sd.valid = false; }
    m_sounds.clear();

    for (auto& ss : m_soundSets)
        if (ss.valid) { ma_sound_group_uninit(&ss.group); ss.valid = false; }
    m_soundSets.clear();
}

// ═════════════════════════════════════════════════════════════
//  Wiedergabe
// ═════════════════════════════════════════════════════════════

bool audio::play_sound(SoundID id, bool loop) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;

    ma_sound& s = m_sounds[id].sound;
    if (!ma_sound_is_ready(&s)) return false;   // async-Laden noch nicht abgeschlossen

    ma_sound_set_spatialization_enabled(&s, MA_FALSE);
    ma_sound_set_looping(&s, loop ? MA_TRUE : MA_FALSE);
    ma_sound_seek_to_pcm_frame(&s, 0);          // immer von vorne starten
    return ma_sound_start(&s) == MA_SUCCESS;
}

bool audio::play_sound_at(SoundID id, glm::vec3 pos, bool loop) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;

    ma_sound& s = m_sounds[id].sound;
    if (!ma_sound_is_ready(&s)) return false;

    ma_sound_set_spatialization_enabled(&s, MA_TRUE);
    ma_sound_set_position(&s, pos.x, pos.y, pos.z);
    ma_sound_set_looping(&s, loop ? MA_TRUE : MA_FALSE);
    ma_sound_seek_to_pcm_frame(&s, 0);
    return ma_sound_start(&s) == MA_SUCCESS;
}

void audio::stop_sound(SoundID id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_stop(&m_sounds[id].sound);
}

void audio::stop_all() {
    std::lock_guard<std::mutex> lock(m_mutex);
    for (auto& sd : m_sounds)
        if (sd.valid) ma_sound_stop(&sd.sound);
}

// ═════════════════════════════════════════════════════════════
//  3-D Listener
//  (miniaudio-Listener-Funktionen sind intern thread-safe →
//   kein extra Mutex nötig)
// ═════════════════════════════════════════════════════════════

void audio::set_listener_position(glm::vec3 pos) {
    ma_engine_listener_set_position(&m_engine, 0, pos.x, pos.y, pos.z);
}

void audio::set_listener_direction(glm::vec3 dir) {
    ma_engine_listener_set_direction(&m_engine, 0, dir.x, dir.y, dir.z);
}

void audio::set_listener_world_up(glm::vec3 up) {
    ma_engine_listener_set_world_up(&m_engine, 0, up.x, up.y, up.z);
}

// ═════════════════════════════════════════════════════════════
//  Lautstärke / Effekte
// ═════════════════════════════════════════════════════════════

void audio::set_master_volume(float volume) {
    // ma_engine_set_volume ist thread-safe laut miniaudio-Docs
    ma_engine_set_volume(&m_engine, volume);
}

void audio::set_sound_set_volume(SoundSet set, float volume) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (set >= m_soundSets.size() || !m_soundSets[set].valid) return;
    ma_sound_group_set_volume(&m_soundSets[set].group, volume);
}

void audio::set_volume(SoundID id, float volume) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_volume(&m_sounds[id].sound, volume);
}

void audio::set_pitch(SoundID id, float pitch) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_pitch(&m_sounds[id].sound, pitch);
}

void audio::set_pan(SoundID id, float pan) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_pan(&m_sounds[id].sound, pan);
}

void audio::set_sound_position(SoundID id, glm::vec3 pos) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return;
    ma_sound_set_position(&m_sounds[id].sound, pos.x, pos.y, pos.z);
}

// ═════════════════════════════════════════════════════════════
//  Status-Abfragen
// ═════════════════════════════════════════════════════════════

// ── Private Helpers (Mutex muss bereits vom Aufrufer gehalten werden) ──

bool audio::_is_ready_nolock(SoundID id) {
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    return ma_sound_is_ready(&m_sounds[id].sound) == MA_TRUE;
}

bool audio::_is_set_ready_nolock(SoundSet set) {
    if (set >= m_soundSets.size() || !m_soundSets[set].valid) return false;
    for (SoundID id : m_soundSets[set].soundIds)
        if (!_is_ready_nolock(id)) return false;
    return true;
}

// ── Öffentliche API ──

bool audio::is_sound_ready(SoundID id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return _is_ready_nolock(id);
}

bool audio::is_sound_playing(SoundID id) {
    std::lock_guard<std::mutex> lock(m_mutex);
    if (id >= m_sounds.size() || !m_sounds[id].valid) return false;
    return ma_sound_is_playing(&m_sounds[id].sound) == MA_TRUE;
}

bool audio::is_sound_set_ready(SoundSet set) {
    std::lock_guard<std::mutex> lock(m_mutex);
    return _is_set_ready_nolock(set);
}

void audio::wait_for_sound_set(SoundSet set) {
    // Kein dauerhafter Lock: Lock wird pro Iteration kurz geholt und wieder freigegeben,
    // damit Lade-Threads nicht blockiert werden.
    while (!is_sound_set_ready(set))
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
}
