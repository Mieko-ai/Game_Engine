#include "BlockLib.h"
#include "core/JsonParser.h"

#include <algorithm>
#include <array>
#include <cctype>
#include <cstdio>

namespace {

// "#RRGGBB" (oder "RRGGBB") -> RGB 0..1. Bei ungültigem Input: Default Mittelgrau.
void parseHexColor(const std::string& hex, float out[3]) {
    out[0] = out[1] = out[2] = 153.0f / 255.0f; // Default

    const char* p = hex.c_str();
    if (*p == '#') ++p;

    auto hexVal = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        c = (char)std::tolower((unsigned char)c);
        if (c >= 'a' && c <= 'f') return 10 + (c - 'a');
        return -1;
    };

    int v[6];
    for (int i = 0; i < 6; ++i) {
        v[i] = (p[i] != '\0') ? hexVal(p[i]) : -1;
        if (v[i] < 0) return; // ungültig -> Default behalten
    }
    out[0] = (v[0] * 16 + v[1]) / 255.0f;
    out[1] = (v[2] * 16 + v[3]) / 255.0f;
    out[2] = (v[4] * 16 + v[5]) / 255.0f;
}

const json::NodePtr* objGet(const json::NodePtr& node, const std::string& key) {
    if (!node || node->kind != json::Node::Kind::Object) return nullptr;
    auto it = node->obj.find(key);
    return it != node->obj.end() ? &it->second : nullptr;
}

// 6-Slot-Texturarray: slot 0=+X, 1=-X, 2=+Y(top), 3=-Y(bottom), 4=+Z, 5=-Z.
struct FaceTex { std::string path; int size = 16; bool set = false; };

// Liest ein Array dieser Form ("textures" ODER "overlay" - identisches Schema)
// und fuellt fehlende Slots aus dem kleinstnummerierten vorhandenen auf, sodass
// ein Ein-Eintrag-Array denselben Look auf alle sechs Faces legt.
void parseFaceTexArray(const json::NodePtr& root, const char* key,
                       std::array<FaceTex, 6>& faces) {
    if (auto t = objGet(root, key); t && (*t)->kind == json::Node::Kind::Array) {
        for (auto& texNode : (*t)->arr) {
            if (!texNode || texNode->kind != json::Node::Kind::Object) continue;
            auto slotN = objGet(texNode, "slot");
            auto pathN = objGet(texNode, "path");
            auto sizeN = objGet(texNode, "size");
            int slot = (slotN && (*slotN)->kind == json::Node::Kind::Num)
                           ? (int)(*slotN)->n : -1;
            if (slot < 0 || slot >= 6) continue;
            if (!pathN || (*pathN)->kind != json::Node::Kind::Str) continue;
            faces[slot].path = (*pathN)->s;
            faces[slot].size = (sizeN && (*sizeN)->kind == json::Node::Kind::Num)
                                   ? (int)(*sizeN)->n : 16;
            faces[slot].set = true;
        }
    }

    int firstSet = -1;
    for (int i = 0; i < 6; ++i)
        if (faces[i].set) { firstSet = i; break; }
    if (firstSet >= 0) {
        for (int i = 0; i < 6; ++i)
            if (!faces[i].set) faces[i] = faces[firstSet];
    }
}

} // anonymous namespace

int BlockLib::getBlock(const std::string& tag) {
    // Fast path: bereits registriert
    {
        std::lock_guard lock(writeMutex_);
        auto it = blocksID_.find(tag);
        if (it != blocksID_.end()) return it->second;
    }

    // Slow path: .json-Datei lesen (außerhalb des Mutex – I/O darf dauern)
    std::string defPath = "assets/MiekoEngine/blocks/" + tag + ".json";
    json::NodePtr root = json::parseFile(defPath);

    // Flat-color for distant LOD levels (no texture sampling). Default mid-grey.
    float color[3];
    color[0] = color[1] = color[2] = 153.0f / 255.0f;
    if (auto c = objGet(root, "color"); c && (*c)->kind == json::Node::Kind::Str)
        parseHexColor((*c)->s, color);

    // Render-Layer (Minecraft-Stil): "renderLayer": "SOLID"/"CUTOUT"/"TRANSPARENT"
    // oder ein Zusatz-Layer aus game.json. Fehlend/unbekannt → SOLID (0).
    uint8_t renderLayer = 0;
    if (auto rl = objGet(root, "renderLayer"); rl && (*rl)->kind == json::Node::Kind::Str) {
        const int idx = layerIndexFor((*rl)->s);
        if (idx >= 0) renderLayer = static_cast<uint8_t>(idx);
        else
            fprintf(stderr, "[BlockLib] %s: unbekannter renderLayer '%s' -> SOLID\n",
                    tag.c_str(), (*rl)->s.c_str());
    }

    // Deckkraft für den TRANSPARENT-Pass (Palette-Alpha); opake Pässe ignorieren sie.
    float alpha = 1.0f;
    if (auto a = objGet(root, "alpha"); a && (*a)->kind == json::Node::Kind::Num)
        alpha = std::min(1.0f, std::max(0.0f, static_cast<float>((*a)->n)));

    // Basistextur pro Face.
    std::array<FaceTex, 6> faces{};
    parseFaceTexArray(root, "textures", faces);

    // Optionales Rand-Overlay pro Face - gleiches Schema wie "textures".
    // Die "size" darf von der der Basistexturen abweichen: der Chunk-Pass bindet
    // das Overlay-Array separat (Unit 3). WICHTIG: alle Overlays einer Welt
    // muessen untereinander dieselbe "size" haben, denn es wird nur EIN
    // Overlay-Array gebunden (Arrays sind nach Frame-Groesse gekeyt).
    // Das Bild ist KEIN einzelner Rahmen, sondern ein 4x4-KACHELBLATT: eine
    // Kachel je Kantenkombination, Index == Kantenmaske (Spalte = U-Bits
    // -U/+U, Zeile = V-Bits -V/+V), Kachelgroesse also size/4. Nur so stossen
    // die Randstreifen benachbarter Bloecke ohne Luecke aneinander; chunk_frag
    // .glsl waehlt die Kachel ueber die Maske aus dem Mesher.
    // Eine Kachel darf NUR an den Kanten Rand tragen, die in ihrem Index
    // stehen - sonst bleibt zwischen zwei gleichen Nachbarbloecken ein Rand
    // stehen. Das Blatt deshalb nicht von Hand malen, sondern aus EINEM
    // gemalten Rahmen erzeugen:
    //     python tools/make_overlay_sheet.py rahmen.png blatt.png
    std::array<FaceTex, 6> overlays{};
    parseFaceTexArray(root, "overlay", overlays);

    // registerTexture ist synchron — muss vom GL-Thread (setUpWorld) aufgerufen werden.
    // Gleiche Pfade nur einmal registrieren.
    std::map<std::string, int> registered;
    auto reg = [&](const FaceTex& f) -> int {
        if (!f.set || f.path.empty()) return -1;
        auto it = registered.find(f.path);
        if (it != registered.end()) return it->second;
        int mid = TextureManager::registerTexture(f.path, f.size, f.size, 1);
        registered.emplace(f.path, mid);
        return mid;
    };
    int faceMid[6];
    for (int f = 0; f < 6; ++f) faceMid[f] = reg(faces[f]);
    int overlayMid[6];
    for (int f = 0; f < 6; ++f) overlayMid[f] = reg(overlays[f]);

    // Insert (Race-Check: anderer Thread könnte schneller gewesen sein)
    {
        std::lock_guard lock(writeMutex_);
        auto [it, inserted] = blocksID_.emplace(tag, (int)blocks_.size());
        if (!inserted) return it->second;

        BlockDef bd{};
        for (int f = 0; f < 6; f++) {
            bd.textureID[f] = (faceMid[f] >= 0)
                ? TextureManager::getBaseLayer(faceMid[f]) : 0;
            if (bd.textureManagerID < 0 && faceMid[f] >= 0)
                bd.textureManagerID = faceMid[f];

            int ovLayer = -1;
            if (overlayMid[f] >= 0) {
                // Das erste Overlay der Welt legt das Array fest.
                const int boundMid = overlayManagerID_.load(std::memory_order_relaxed);
                if (boundMid < 0)
                    overlayManagerID_.store(overlayMid[f], std::memory_order_release);
                if (boundMid < 0 || TextureManager::getArrayIndex(boundMid) ==
                                        TextureManager::getArrayIndex(overlayMid[f])) {
                    ovLayer = TextureManager::getBaseLayer(overlayMid[f]);
                } else {
                    fprintf(stderr, "[BlockLib] %s: Overlay '%s' (size %d) liegt in einem "
                                    "anderen Textur-Array als die uebrigen Overlays -> ignoriert. "
                                    "Alle Overlays brauchen dieselbe size.\n",
                            tag.c_str(), overlays[f].path.c_str(), overlays[f].size);
                }
            }
            // Die LUT transportiert den Layer als ein Byte -> 0..255.
            bd.overlayTextureID[f] = (ovLayer >= 0 && ovLayer <= 255) ? ovLayer : -1;
            if (bd.overlayTextureID[f] >= 0) bd.hasOverlay = true;
        }
        if (bd.hasOverlay) anyOverlay_.store(true, std::memory_order_release);
        bd.color[0] = color[0];
        bd.color[1] = color[1];
        bd.color[2] = color[2];
        bd.alpha       = alpha;
        bd.renderLayer = renderLayer;

        int newId = (int)blocks_.size();
        blocks_.push_back(bd);
        // Release-Store: Render-Thread sieht blocks_[newId] vollständig
        blockCount_.store(newId + 1, std::memory_order_release);
        return newId;
    }
}
