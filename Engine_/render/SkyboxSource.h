// Skybox-Quelle: regelt, woher die 6 Cubemap-Faces stammen.
// Aktuell: JsonSkyboxSource liest ein skybox.json mit Datei-Pfaden.
// Später austauschbar gegen eine code-generierte Quelle (ProceduralSkyboxSource),
// ohne Skybox::init zu ändern.
#pragma once
#include <array>
#include <string>
#include <vector>
#include <iostream>

#include "core/JsonParser.h"
#include "stb_image.h"

// Eine CPU-seitige RGBA8-Face. Leer (w==0) => Face konnte nicht geladen werden.
struct CubeFaceImage {
    std::vector<unsigned char> pixels;
    int w = 0;
    int h = 0;
};

// Reihenfolge entspricht den GL-Cubemap-Targets:
// 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z.
struct SkyboxFaces {
    std::array<CubeFaceImage, 6> f;
};

struct SkyboxSource {
    virtual ~SkyboxSource() = default;
    virtual SkyboxFaces load() = 0;
};

// Liest die 6 Face-Pfade aus einem skybox.json:
//   { "type":"files", "faces": { "px":..,"nx":..,"py":..,"ny":..,"pz":..,"nz":.. } }
class JsonSkyboxSource : public SkyboxSource {
public:
    explicit JsonSkyboxSource(std::string jsonPath) : jsonPath_(std::move(jsonPath)) {}

    SkyboxFaces load() override {
        SkyboxFaces out;

        json::NodePtr root;
        try {
            root = json::parseFile(jsonPath_);
        } catch (const std::exception& e) {
            std::cerr << "[Skybox] skybox.json nicht ladbar: " << e.what() << "\n";
            return out; // alle Faces leer => Fail-soft
        }

        const json::NodePtr* faces = objGet(root, "faces");
        if (!faces) {
            std::cerr << "[Skybox] skybox.json ohne 'faces': " << jsonPath_ << "\n";
            return out;
        }

        // Cubemap-Konvention: kein vertikaler Flip (anders als TextureManager).
        stbi_set_flip_vertically_on_load(false);

        // Form A: "faces" als Array mit 6 Pfaden in fester Reihenfolge
        // (+X, -X, +Y, -Y, +Z, -Z  =  rechts, links, oben, unten, vorne, hinten).
        if ((*faces)->kind == json::Node::Kind::Array) {
            const auto& arr = (*faces)->arr;
            if (arr.size() != 6)
                std::cerr << "[Skybox] 'faces'-Array hat " << arr.size()
                          << " statt 6 Einträgen: " << jsonPath_ << "\n";
            for (int i = 0; i < 6 && i < (int)arr.size(); ++i)
                if (arr[i] && arr[i]->kind == json::Node::Kind::Str)
                    out.f[i] = loadImage(arr[i]->s);
            return out;
        }

        // Form B: "faces" als Objekt mit benannten Keys px/nx/py/ny/pz/nz.
        static constexpr const char* keys[6] = { "px", "nx", "py", "ny", "pz", "nz" };
        for (int i = 0; i < 6; ++i) {
            const json::NodePtr* p = objGet(*faces, keys[i]);
            if (!p || (*p)->kind != json::Node::Kind::Str) continue;
            out.f[i] = loadImage((*p)->s);
        }
        return out;
    }

private:
    static const json::NodePtr* objGet(const json::NodePtr& node, const std::string& key) {
        if (!node || node->kind != json::Node::Kind::Object) return nullptr;
        auto it = node->obj.find(key);
        return it != node->obj.end() ? &it->second : nullptr;
    }

    static CubeFaceImage loadImage(const std::string& path) {
        CubeFaceImage img;
        int comp = 0;
        unsigned char* data = stbi_load(path.c_str(), &img.w, &img.h, &comp, STBI_rgb_alpha);
        if (!data) {
            std::cerr << "[Skybox] Face FAIL: " << path << "\n";
            img.w = img.h = 0;
            return img;
        }
        size_t bytes = (size_t)img.w * (size_t)img.h * 4;
        img.pixels.assign(data, data + bytes);
        stbi_image_free(data);
        return img;
    }

    std::string jsonPath_;
};

// TODO: ProceduralSkyboxSource — generiert die 6 Faces im Code (z. B. Himmel-Gradient),
// implementiert dasselbe SkyboxSource::load() und ersetzt JsonSkyboxSource in setUpWorld().
