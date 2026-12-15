#include "GltfModelImporter.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <limits>
#include <stdexcept>
#include <unordered_map>

#include <glm/gtc/matrix_transform.hpp>

#include "core/JsonParser.h"
#include "resources/TexturLibary/TextureManager.h"

namespace {

using json::Node;
using json::NodePtr;

NodePtr member(const NodePtr& node, const char* key) {
    if (!node || node->kind != Node::Kind::Object) return {};
    auto it = node->obj.find(key);
    return it == node->obj.end() ? NodePtr{} : it->second;
}

int numberInt(const NodePtr& node, int fallback = -1) {
    return node && node->kind == Node::Kind::Num ? static_cast<int>(node->n) : fallback;
}

float numberFloat(const NodePtr& node, float fallback = 0.0f) {
    return node && node->kind == Node::Kind::Num ? static_cast<float>(node->n) : fallback;
}

std::string stringValue(const NodePtr& node, const std::string& fallback = {}) {
    return node && node->kind == Node::Kind::Str ? node->s : fallback;
}

std::string decodeUriPath(const std::string& uri) {
    const auto hexValue = [](char c) -> int {
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
    };

    std::string decoded;
    decoded.reserve(uri.size());
    for (size_t i = 0; i < uri.size(); ++i) {
        if (uri[i] != '%') {
            decoded.push_back(uri[i]);
            continue;
        }

        if (i + 2 >= uri.size())
            throw std::runtime_error("glTF: ungültige URI-Kodierung: " + uri);
        const int high = hexValue(uri[i + 1]);
        const int low = hexValue(uri[i + 2]);
        if (high < 0 || low < 0)
            throw std::runtime_error("glTF: ungültige URI-Kodierung: " + uri);
        decoded.push_back(static_cast<char>((high << 4) | low));
        i += 2;
    }
    return decoded;
}

bool boolValue(const NodePtr& node, bool fallback = false) {
    return node && node->kind == Node::Kind::Bool ? node->b : fallback;
}

bool validMinFilter(GLint filter) {
    return filter == GL_NEAREST || filter == GL_LINEAR ||
           filter == GL_NEAREST_MIPMAP_NEAREST || filter == GL_LINEAR_MIPMAP_NEAREST ||
           filter == GL_NEAREST_MIPMAP_LINEAR || filter == GL_LINEAR_MIPMAP_LINEAR;
}

bool validMagFilter(GLint filter) {
    return filter == GL_NEAREST || filter == GL_LINEAR;
}

bool validWrapMode(GLint mode) {
    return mode == GL_CLAMP_TO_EDGE || mode == GL_MIRRORED_REPEAT || mode == GL_REPEAT;
}

NodePtr arrayItem(const NodePtr& node, size_t index) {
    if (!node || node->kind != Node::Kind::Array || index >= node->arr.size()) return {};
    return node->arr[index];
}

std::vector<NodePtr> arrayValues(const NodePtr& node) {
    return node && node->kind == Node::Kind::Array ? node->arr : std::vector<NodePtr>{};
}

std::vector<float> floatArray(const NodePtr& node, size_t expectedCount,
                              const char* description) {
    if (!node || node->kind != Node::Kind::Array || node->arr.size() != expectedCount)
        throw std::runtime_error(std::string("glTF: ungültiges ") + description);
    std::vector<float> result;
    result.reserve(expectedCount);
    for (const NodePtr& item : node->arr) {
        if (!item || item->kind != Node::Kind::Num)
            throw std::runtime_error(std::string("glTF: ungültiger Zahlenwert in ") + description);
        result.push_back(static_cast<float>(item->n));
    }
    return result;
}

struct BufferViewInfo {
    int buffer = 0;
    size_t offset = 0;
    size_t length = 0;
    size_t stride = 0;
};

struct AccessorInfo {
    int view = -1;
    size_t offset = 0;
    size_t count = 0;
    int componentType = 0;
    int components = 0;
    bool normalized = false;
};

int componentCount(const std::string& type) {
    if (type == "SCALAR") return 1;
    if (type == "VEC2") return 2;
    if (type == "VEC3") return 3;
    if (type == "VEC4") return 4;
    if (type == "MAT4") return 16;
    throw std::runtime_error("glTF: nicht unterstützter Accessor-Typ: " + type);
}

size_t componentSize(int type) {
    switch (type) {
        case 5120: case 5121: return 1;
        case 5122: case 5123: return 2;
        case 5125: case 5126: return 4;
        default: throw std::runtime_error("glTF: nicht unterstützter componentType");
    }
}

class Accessors {
public:
    Accessors(const NodePtr& root, const std::vector<std::vector<unsigned char>>& buffers) : buffers_(buffers) {
        for (const NodePtr& view : arrayValues(member(root, "bufferViews"))) {
            BufferViewInfo info;
            info.buffer = numberInt(member(view, "buffer"), 0);
            info.offset = static_cast<size_t>(std::max(0, numberInt(member(view, "byteOffset"), 0)));
            info.length = static_cast<size_t>(std::max(0, numberInt(member(view, "byteLength"), 0)));
            info.stride = static_cast<size_t>(std::max(0, numberInt(member(view, "byteStride"), 0)));
            views_.push_back(info);
        }

        for (const NodePtr& accessor : arrayValues(member(root, "accessors"))) {
            AccessorInfo info;
            info.view = numberInt(member(accessor, "bufferView"));
            info.offset = static_cast<size_t>(std::max(0, numberInt(member(accessor, "byteOffset"), 0)));
            info.count = static_cast<size_t>(std::max(0, numberInt(member(accessor, "count"), 0)));
            info.componentType = numberInt(member(accessor, "componentType"), 0);
            info.components = componentCount(stringValue(member(accessor, "type")));
            NodePtr normalized = member(accessor, "normalized");
            info.normalized = normalized && normalized->kind == Node::Kind::Bool && normalized->b;
            if (info.view < 0)
                throw std::runtime_error("glTF: sparse oder bufferView-loser Accessor wird nicht unterstützt");
            validateAccessorRange(info);
            accessors_.push_back(info);
        }
    }

    size_t count(int accessorIndex) const {
        return accessor(accessorIndex).count;
    }

    std::vector<float> readFloats(int accessorIndex, int expectedComponents) const {
        const AccessorInfo& acc = accessor(accessorIndex);
        if (acc.components != expectedComponents)
            throw std::runtime_error("glTF: unerwartete Anzahl Accessor-Komponenten");
        validateAccessorRange(acc);
        std::vector<float> result(acc.count * static_cast<size_t>(acc.components));
        for (size_t i = 0; i < acc.count; ++i)
            for (int c = 0; c < acc.components; ++c)
                result[i * acc.components + c] = readFloat(acc, i, c);
        return result;
    }

    std::vector<uint32_t> readUnsigned(int accessorIndex, int expectedComponents = 1) const {
        const AccessorInfo& acc = accessor(accessorIndex);
        if (acc.components != expectedComponents)
            throw std::runtime_error("glTF: unerwartete Anzahl Integer-Accessor-Komponenten");
        validateAccessorRange(acc);
        std::vector<uint32_t> result(acc.count * static_cast<size_t>(acc.components));
        for (size_t i = 0; i < acc.count; ++i) {
            const unsigned char* src = element(acc, i);
            for (int c = 0; c < acc.components; ++c) {
                const unsigned char* value = src + c * componentSize(acc.componentType);
                const size_t target = i * static_cast<size_t>(acc.components) + static_cast<size_t>(c);
                switch (acc.componentType) {
                    case 5121: result[target] = *value; break;
                    case 5123: { uint16_t v; std::memcpy(&v, value, sizeof(v)); result[target] = v; break; }
                    case 5125: std::memcpy(&result[target], value, sizeof(uint32_t)); break;
                    default: throw std::runtime_error("glTF: Integer-Accessor muss unsigned sein");
                }
            }
        }
        return result;
    }

    std::vector<glm::mat4> readMat4(int accessorIndex) const {
        const AccessorInfo& acc = accessor(accessorIndex);
        if (acc.components != 16 || acc.componentType != 5126)
            throw std::runtime_error("glTF: inverseBindMatrices muss MAT4/FLOAT sein");
        std::vector<float> raw = readFloats(accessorIndex, 16);
        std::vector<glm::mat4> result(acc.count, glm::mat4(1.0f));
        for (size_t i = 0; i < acc.count; ++i)
            for (int c = 0; c < 4; ++c)
                for (int r = 0; r < 4; ++r)
                    result[i][c][r] = raw[i * 16 + c * 4 + r];
        return result;
    }

private:
    void validateAccessorRange(const AccessorInfo& acc) const {
        if (acc.view < 0 || static_cast<size_t>(acc.view) >= views_.size())
            throw std::runtime_error("glTF: Accessor-BufferView-Index außerhalb des Bereichs");
        if (acc.count == 0)
            throw std::runtime_error("glTF: Accessor muss mindestens ein Element enthalten");

        const BufferViewInfo& view = views_[static_cast<size_t>(acc.view)];
        if (view.buffer < 0 || static_cast<size_t>(view.buffer) >= buffers_.size())
            throw std::runtime_error("glTF: BufferView-Buffer-Index außerhalb des Bereichs");

        const size_t packedSize = componentSize(acc.componentType) *
                                  static_cast<size_t>(acc.components);
        const size_t stride = view.stride ? view.stride : packedSize;
        if (stride < packedSize)
            throw std::runtime_error("glTF: Accessor-Stride ist kleiner als ein Element");
        if (acc.offset > view.length || packedSize > view.length - acc.offset)
            throw std::runtime_error("glTF: Accessor liegt außerhalb seines BufferViews");

        const size_t lastIndex = acc.count - 1;
        if (lastIndex > (std::numeric_limits<size_t>::max() - acc.offset - packedSize) / stride)
            throw std::runtime_error("glTF: Accessor-Größe läuft über");
        const size_t relativeEnd = acc.offset + lastIndex * stride + packedSize;
        if (relativeEnd > view.length)
            throw std::runtime_error("glTF: Accessor greift außerhalb des BufferViews zu");

        const auto& buffer = buffers_[static_cast<size_t>(view.buffer)];
        if (view.offset > buffer.size() || relativeEnd > buffer.size() - view.offset)
            throw std::runtime_error("glTF: BufferView liegt außerhalb des Buffers");
    }

    const AccessorInfo& accessor(int index) const {
        if (index < 0 || static_cast<size_t>(index) >= accessors_.size())
            throw std::runtime_error("glTF: Accessor-Index außerhalb des Bereichs");
        return accessors_[static_cast<size_t>(index)];
    }

    const unsigned char* element(const AccessorInfo& acc, size_t item) const {
        const BufferViewInfo& view = views_.at(static_cast<size_t>(acc.view));
        const auto& buffer = buffers_.at(static_cast<size_t>(view.buffer));
        const size_t packedSize = componentSize(acc.componentType) * static_cast<size_t>(acc.components);
        const size_t stride = view.stride ? view.stride : packedSize;
        const size_t offset = view.offset + acc.offset + item * stride;
        if (offset > buffer.size() || packedSize > buffer.size() - offset ||
            acc.offset + item * stride + packedSize > view.length)
            throw std::runtime_error("glTF: Accessor greift außerhalb des Buffers zu");
        return buffer.data() + offset;
    }

    float readFloat(const AccessorInfo& acc, size_t item, int component) const {
        const unsigned char* src = element(acc, item) + component * componentSize(acc.componentType);
        switch (acc.componentType) {
            case 5126: { float v; std::memcpy(&v, src, sizeof(v)); return v; }
            case 5121: return acc.normalized ? (*src / 255.0f) : static_cast<float>(*src);
            case 5123: {
                uint16_t v; std::memcpy(&v, src, sizeof(v));
                return acc.normalized ? (v / 65535.0f) : static_cast<float>(v);
            }
            case 5120: {
                int8_t v; std::memcpy(&v, src, sizeof(v));
                return acc.normalized ? std::max(-1.0f, v / 127.0f) : static_cast<float>(v);
            }
            case 5122: {
                int16_t v; std::memcpy(&v, src, sizeof(v));
                return acc.normalized ? std::max(-1.0f, v / 32767.0f) : static_cast<float>(v);
            }
            default: throw std::runtime_error("glTF: nicht numerischer Accessor");
        }
    }

    std::vector<std::vector<unsigned char>> buffers_;
    std::vector<BufferViewInfo> views_;
    std::vector<AccessorInfo> accessors_;
};

std::vector<unsigned char> readBinaryFile(const std::filesystem::path& path) {
    std::ifstream file(path, std::ios::binary);
    if (!file) throw std::runtime_error("glTF: Bufferdatei nicht gefunden: " + path.string());
    file.seekg(0, std::ios::end);
    const std::streamoff length = file.tellg();
    if (length < 0) throw std::runtime_error("glTF: Buffergröße konnte nicht gelesen werden");
    file.seekg(0, std::ios::beg);
    std::vector<unsigned char> data(static_cast<size_t>(length));
    if (!data.empty() && !file.read(reinterpret_cast<char*>(data.data()), length))
        throw std::runtime_error("glTF: Bufferdatei konnte nicht vollständig gelesen werden");
    return data;
}

glm::mat4 nodeLocalMatrix(const NodePtr& node, ModelNode& out) {
    NodePtr matrixNode = member(node, "matrix");
    if (matrixNode) {
        const auto values = floatArray(matrixNode, 16, "node.matrix");
        glm::mat4 matrix(1.0f);
        for (int c = 0; c < 4; ++c)
            for (int r = 0; r < 4; ++r)
                matrix[c][r] = values[c * 4 + r];
        out.localMatrix = matrix;
        out.hasMatrixTransform = true;
        out.translation = glm::vec3(matrix[3]);
        out.scale = {glm::length(glm::vec3(matrix[0])),
                     glm::length(glm::vec3(matrix[1])),
                     glm::length(glm::vec3(matrix[2]))};
        if (out.scale.x <= 0.0f || out.scale.y <= 0.0f || out.scale.z <= 0.0f)
            throw std::runtime_error("glTF: node.matrix hat eine nicht invertierbare Skalierung");
        glm::mat3 rotation;
        rotation[0] = glm::vec3(matrix[0]) / out.scale.x;
        rotation[1] = glm::vec3(matrix[1]) / out.scale.y;
        rotation[2] = glm::vec3(matrix[2]) / out.scale.z;
        if (glm::determinant(rotation) < 0.0f) {
            out.scale.x = -out.scale.x;
            rotation[0] = -rotation[0];
        }
        out.rotation = glm::normalize(glm::quat_cast(rotation));
        return matrix;
    }

    if (NodePtr translation = member(node, "translation")) {
        auto v = floatArray(translation, 3, "node.translation");
        out.translation = {v[0], v[1], v[2]};
    }
    if (NodePtr rotation = member(node, "rotation")) {
        auto v = floatArray(rotation, 4, "node.rotation");
        out.rotation = glm::normalize(glm::quat(v[3], v[0], v[1], v[2]));
    }
    if (NodePtr scale = member(node, "scale")) {
        auto v = floatArray(scale, 3, "node.scale");
        out.scale = {v[0], v[1], v[2]};
    }
    return glm::translate(glm::mat4(1.0f), out.translation) *
           glm::mat4_cast(out.rotation) * glm::scale(glm::mat4(1.0f), out.scale);
}

int attributeAccessor(const NodePtr& attributes, const char* name) {
    return numberInt(member(attributes, name));
}

struct MaterialInfo {
    TextureHandle texture = -1;
    glm::vec4 baseColor{1.0f};
    ModelAlphaMode alphaMode = ModelAlphaMode::Opaque;
    float alphaCutoff = 0.5f;
    bool doubleSided = false;
    bool outline = false;
};

std::vector<MaterialInfo> loadMaterials(const NodePtr& root,
                                        const std::filesystem::path& modelPath) {
    const auto images = arrayValues(member(root, "images"));
    const auto textures = arrayValues(member(root, "textures"));
    const auto samplers = arrayValues(member(root, "samplers"));
    std::vector<MaterialInfo> result;

    for (const NodePtr& material : arrayValues(member(root, "materials"))) {
        MaterialInfo info;
        const std::string materialName = stringValue(member(material, "name"));
        NodePtr pbr = member(material, "pbrMetallicRoughness");
        if (NodePtr color = member(pbr, "baseColorFactor")) {
            auto v = floatArray(color, 4, "baseColorFactor");
            info.baseColor = {v[0], v[1], v[2], v[3]};
        }
        const std::string alphaMode = stringValue(member(material, "alphaMode"), "OPAQUE");
        if (alphaMode == "MASK") info.alphaMode = ModelAlphaMode::Mask;
        else if (alphaMode == "BLEND") info.alphaMode = ModelAlphaMode::Blend;
        else if (alphaMode != "OPAQUE")
            throw std::runtime_error("glTF: unbekannter alphaMode '" + alphaMode + "'");
        info.alphaCutoff = std::clamp(numberFloat(member(material, "alphaCutoff"), 0.5f), 0.0f, 1.0f);
        info.doubleSided = boolValue(member(material, "doubleSided"), false);

        // glTF has no standard outline-material property. Prefer an explicit
        // engine extra; also support the named outline-shell convention used by
        // assets such as OH_Outline_Material.
        const NodePtr engineExtras = member(member(material, "extras"), "miekoEngine");
        info.outline = boolValue(member(engineExtras, "outline"), false) ||
                       materialName == "OH_Outline_Material" ||
                       materialName.find("_Outline_Material") != std::string::npos;
        const int textureIndex = numberInt(member(member(pbr, "baseColorTexture"), "index"));
        if (textureIndex >= 0 && static_cast<size_t>(textureIndex) < textures.size()) {
            const int sourceIndex = numberInt(member(textures[textureIndex], "source"));
            if (sourceIndex >= 0 && static_cast<size_t>(sourceIndex) < images.size()) {
                const std::string uri = stringValue(member(images[sourceIndex], "uri"));
                if (!uri.empty() && uri.rfind("data:", 0) != 0) {
                    const std::string imagePath = (modelPath.parent_path() /
                        std::filesystem::path(decodeUriPath(uri))).lexically_normal().string();
                    // glTF defaults: LINEAR_MIPMAP_LINEAR / LINEAR / REPEAT.
                    GLint minFilter = GL_LINEAR_MIPMAP_LINEAR;
                    GLint magFilter = GL_LINEAR;
                    GLint wrapS = GL_REPEAT;
                    GLint wrapT = GL_REPEAT;
                    const int samplerIndex = numberInt(member(textures[textureIndex], "sampler"));
                    if (samplerIndex >= 0) {
                        if (static_cast<size_t>(samplerIndex) >= samplers.size())
                            throw std::runtime_error("glTF: texture sampler index außerhalb des Bereichs");
                        const NodePtr& sampler = samplers[static_cast<size_t>(samplerIndex)];
                        minFilter = numberInt(member(sampler, "minFilter"), GL_LINEAR_MIPMAP_LINEAR);
                        magFilter = numberInt(member(sampler, "magFilter"), GL_LINEAR);
                        wrapS = numberInt(member(sampler, "wrapS"), GL_REPEAT);
                        wrapT = numberInt(member(sampler, "wrapT"), GL_REPEAT);
                    }
                    if (!validMinFilter(minFilter) || !validMagFilter(magFilter) ||
                        !validWrapMode(wrapS) || !validWrapMode(wrapT))
                        throw std::runtime_error("glTF: ungültiger Texture-Sampler");

                    // glTF UVs use the upper-left image origin. Sprite sheets
                    // keep their vertical flip; model textures retain glTF's
                    // sampler filtering and wrap modes.
                    info.texture = TextureManager::enqueueImageLoadRequest(imagePath,
                                                                           false,
                                                                           true,
                                                                           minFilter,
                                                                           magFilter,
                                                                           wrapS,
                                                                           wrapT);
                }
            }
        }
        result.push_back(info);
    }
    return result;
}

ModelCpuData loadGltf(const std::string& inputPath) {
    const std::filesystem::path modelPath = std::filesystem::path(inputPath).lexically_normal();
    const NodePtr root = json::parseFile(modelPath.string());
    if (!root || root->kind != Node::Kind::Object)
        throw std::runtime_error("glTF: Wurzel muss ein JSON-Objekt sein");
    const std::string version = stringValue(member(member(root, "asset"), "version"));
    if (version.rfind("2.", 0) != 0)
        throw std::runtime_error("glTF: unterstützt wird Formatversion 2.x");

    std::vector<std::vector<unsigned char>> buffers;
    for (const NodePtr& buffer : arrayValues(member(root, "buffers"))) {
        const std::string uri = stringValue(member(buffer, "uri"));
        if (uri.empty() || uri.rfind("data:", 0) == 0)
            throw std::runtime_error("glTF: erwartet externe .bin-Buffer (keine data:-URI/GLB-Datei)");
        buffers.push_back(readBinaryFile((modelPath.parent_path() /
            std::filesystem::path(decodeUriPath(uri))).lexically_normal()));
    }
    if (buffers.empty()) throw std::runtime_error("glTF: keine externen Buffer gefunden");
    Accessors accessors(root, buffers);

    ModelCpuData output;
    output.asset.path = modelPath.string();
    const auto nodes = arrayValues(member(root, "nodes"));
    output.asset.nodes.resize(nodes.size());
    for (size_t i = 0; i < nodes.size(); ++i) {
        output.asset.nodes[i].name = stringValue(member(nodes[i], "name"));
        nodeLocalMatrix(nodes[i], output.asset.nodes[i]);
    }
    for (size_t parent = 0; parent < nodes.size(); ++parent) {
        for (const NodePtr& child : arrayValues(member(nodes[parent], "children"))) {
            const int childIndex = numberInt(child);
            if (childIndex < 0 || static_cast<size_t>(childIndex) >= nodes.size())
                throw std::runtime_error("glTF: node child index außerhalb des Bereichs");
            output.asset.nodes[childIndex].parent = static_cast<int>(parent);
        }
    }

    for (const NodePtr& skinNode : arrayValues(member(root, "skins"))) {
        ModelSkin skin;
        for (const NodePtr& joint : arrayValues(member(skinNode, "joints"))) {
            const int index = numberInt(joint);
            if (index < 0 || static_cast<size_t>(index) >= nodes.size())
                throw std::runtime_error("glTF: skin joint index außerhalb des Bereichs");
            skin.jointNodes.push_back(static_cast<uint32_t>(index));
        }
        const int ibm = numberInt(member(skinNode, "inverseBindMatrices"));
        if (ibm >= 0) skin.inverseBindMatrices = accessors.readMat4(ibm);
        else skin.inverseBindMatrices.assign(skin.jointNodes.size(), glm::mat4(1.0f));
        if (skin.inverseBindMatrices.size() != skin.jointNodes.size())
            throw std::runtime_error("glTF: inverseBindMatrices-Anzahl passt nicht zur Gelenkzahl");
        output.asset.skins.push_back(std::move(skin));
    }

    const auto materials = loadMaterials(root, modelPath);
    const auto meshes = arrayValues(member(root, "meshes"));
    const auto appendMesh = [&](int meshIndex, int skinIndex, int nodeIndex) {
        if (meshIndex < 0 || static_cast<size_t>(meshIndex) >= meshes.size())
            throw std::runtime_error("glTF: mesh index außerhalb des Bereichs");
        for (const NodePtr& primitive : arrayValues(member(meshes[meshIndex], "primitives"))) {
            const int mode = numberInt(member(primitive, "mode"), 4);
            if (mode != 4)
                throw std::runtime_error("glTF: aktuell werden nur TRIANGLES unterstützt");
            const NodePtr attributes = member(primitive, "attributes");
            const int positionAccessor = attributeAccessor(attributes, "POSITION");
            if (positionAccessor < 0)
                throw std::runtime_error("glTF: Primitive ohne POSITION");

            const auto positions = accessors.readFloats(positionAccessor, 3);
            const size_t vertexCount = accessors.count(positionAccessor);
            const int normalAccessor = attributeAccessor(attributes, "NORMAL");
            const int uvAccessor = attributeAccessor(attributes, "TEXCOORD_0");
            const int jointsAccessor = attributeAccessor(attributes, "JOINTS_0");
            const int weightsAccessor = attributeAccessor(attributes, "WEIGHTS_0");
            const auto normals = normalAccessor >= 0 ? accessors.readFloats(normalAccessor, 3) : std::vector<float>{};
            const auto uvs = uvAccessor >= 0 ? accessors.readFloats(uvAccessor, 2) : std::vector<float>{};
            const auto joints = jointsAccessor >= 0 ? accessors.readUnsigned(jointsAccessor, 4) : std::vector<uint32_t>{};
            const auto weights = weightsAccessor >= 0 ? accessors.readFloats(weightsAccessor, 4) : std::vector<float>{};

            if (skinIndex >= 0 && (jointsAccessor < 0 || weightsAccessor < 0))
                throw std::runtime_error("glTF: Primitive mit Skin braucht JOINTS_0 und WEIGHTS_0");
            if ((jointsAccessor >= 0) != (weightsAccessor >= 0))
                throw std::runtime_error("glTF: JOINTS_0 und WEIGHTS_0 müssen gemeinsam vorhanden sein");
            if (normalAccessor >= 0 && accessors.count(normalAccessor) != vertexCount)
                throw std::runtime_error("glTF: NORMAL-Anzahl passt nicht zu POSITION");
            if (uvAccessor >= 0 && accessors.count(uvAccessor) != vertexCount)
                throw std::runtime_error("glTF: TEXCOORD_0-Anzahl passt nicht zu POSITION");
            if (jointsAccessor >= 0 && (accessors.count(jointsAccessor) != vertexCount ||
                                        accessors.count(weightsAccessor) != vertexCount))
                throw std::runtime_error("glTF: Skin-Attribut-Anzahl passt nicht zu POSITION");

            MeshData meshData;
            meshData.vertices.resize(vertexCount);
            for (size_t i = 0; i < vertexCount; ++i) {
                Vertex& vertex = meshData.vertices[i];
                vertex.position = {positions[i * 3], positions[i * 3 + 1], positions[i * 3 + 2]};
                if (!normals.empty()) {
                    vertex.normal = glm::normalize(glm::vec3(normals[i * 3], normals[i * 3 + 1], normals[i * 3 + 2]));
                }
                if (!uvs.empty()) vertex.uv = {uvs[i * 2], uvs[i * 2 + 1]};
                if (!joints.empty()) {
                    vertex.boneIndices = glm::uvec4(joints[i * 4], joints[i * 4 + 1], joints[i * 4 + 2], joints[i * 4 + 3]);
                    vertex.boneWeights = glm::vec4(weights[i * 4], weights[i * 4 + 1], weights[i * 4 + 2], weights[i * 4 + 3]);
                    const float weightSum = vertex.boneWeights.x + vertex.boneWeights.y +
                                            vertex.boneWeights.z + vertex.boneWeights.w;
                    if (weightSum > 0.0f) vertex.boneWeights /= weightSum;
                    if (skinIndex >= 0) {
                        const size_t jointCount = output.asset.skins.at(static_cast<size_t>(skinIndex)).jointNodes.size();
                        for (int j = 0; j < 4; ++j)
                            if (vertex.boneWeights[j] > 0.0f && vertex.boneIndices[j] >= jointCount)
                                throw std::runtime_error("glTF: Vertex referenziert ungültiges Skin-Gelenk");
                    }
                }
                // Unskinned nodes can still be animated in glTF (for example
                // hair accessories). Route their node-global matrix through the
                // same GPU palette path instead of baking only the bind pose.
                if (skinIndex < 0 && nodeIndex >= 0) {
                    vertex.boneIndices = glm::uvec4(0);
                    vertex.boneWeights = glm::vec4(1.0f, 0.0f, 0.0f, 0.0f);
                }
            }

            const int indicesAccessor = numberInt(member(primitive, "indices"));
            if (indicesAccessor >= 0) meshData.indices = accessors.readUnsigned(indicesAccessor);
            else {
                meshData.indices.resize(vertexCount);
                for (size_t i = 0; i < vertexCount; ++i)
                    meshData.indices[i] = static_cast<uint32_t>(i);
            }
            for (uint32_t index : meshData.indices)
                if (index >= vertexCount) throw std::runtime_error("glTF: Index außerhalb der Vertexdaten");

            const int materialIndex = numberInt(member(primitive, "material"));
            MaterialInfo material;
            if (materialIndex >= 0 && static_cast<size_t>(materialIndex) < materials.size())
                material = materials[materialIndex];

            ModelPart part;
            part.texture = material.texture;
            part.baseColor = material.baseColor;
            part.node = nodeIndex;
            part.skin = skinIndex;
            part.alphaMode = material.alphaMode;
            part.alphaCutoff = material.alphaCutoff;
            part.doubleSided = material.doubleSided;
            part.outline = material.outline;
            output.asset.parts.push_back(part);
            output.meshes.push_back(std::move(meshData));
        }
    };

    if (nodes.empty()) {
        for (size_t i = 0; i < meshes.size(); ++i)
            appendMesh(static_cast<int>(i), -1, -1);
    } else {
        for (size_t nodeIndex = 0; nodeIndex < nodes.size(); ++nodeIndex) {
            const NodePtr& node = nodes[nodeIndex];
            const int meshIndex = numberInt(member(node, "mesh"));
            if (meshIndex < 0) continue;
            const int skinIndex = numberInt(member(node, "skin"));
            if (skinIndex >= 0 && static_cast<size_t>(skinIndex) >= output.asset.skins.size())
                throw std::runtime_error("glTF: node skin index außerhalb des Bereichs");
            appendMesh(meshIndex, skinIndex, static_cast<int>(nodeIndex));
        }
    }
    if (output.meshes.empty()) throw std::runtime_error("glTF: keine renderbaren Triangle-Primitives gefunden");

    for (size_t animationIndex = 0;
         animationIndex < arrayValues(member(root, "animations")).size(); ++animationIndex) {
        const NodePtr animationNode = arrayItem(member(root, "animations"), animationIndex);
        ModelAnimationClip clip;
        clip.name = stringValue(member(animationNode, "name"), "animation_" + std::to_string(animationIndex));
        const auto samplers = arrayValues(member(animationNode, "samplers"));
        for (const NodePtr& channelNode : arrayValues(member(animationNode, "channels"))) {
            const int samplerIndex = numberInt(member(channelNode, "sampler"));
            if (samplerIndex < 0 || static_cast<size_t>(samplerIndex) >= samplers.size())
                throw std::runtime_error("glTF: Animation-Sampler-Index außerhalb des Bereichs");
            const NodePtr target = member(channelNode, "target");
            const int nodeIndex = numberInt(member(target, "node"));
            if (nodeIndex < 0 || static_cast<size_t>(nodeIndex) >= output.asset.nodes.size())
                throw std::runtime_error("glTF: Animation-Target-Node fehlt oder ist ungültig");
            const std::string path = stringValue(member(target, "path"));
            ModelAnimationChannel channel;
            channel.node = static_cast<uint32_t>(nodeIndex);
            int valueComponents = 0;
            if (path == "translation") { channel.path = ModelAnimationPath::Translation; valueComponents = 3; }
            else if (path == "rotation") { channel.path = ModelAnimationPath::Rotation; valueComponents = 4; }
            else if (path == "scale") { channel.path = ModelAnimationPath::Scale; valueComponents = 3; }
            else continue; // morph-weight channels benötigen einen anderen Vertexpfad

            const NodePtr sampler = samplers[samplerIndex];
            const int inputAccessor = numberInt(member(sampler, "input"));
            const int outputAccessor = numberInt(member(sampler, "output"));
            channel.times = accessors.readFloats(inputAccessor, 1);
            const auto values = accessors.readFloats(outputAccessor, valueComponents);
            if (channel.times.size() != accessors.count(outputAccessor))
                throw std::runtime_error("glTF: Animationszeiten und Werte haben unterschiedliche Länge");
            channel.values.resize(channel.times.size());
            for (size_t i = 0; i < channel.times.size(); ++i) {
                if (valueComponents == 3)
                    channel.values[i] = {values[i * 3], values[i * 3 + 1], values[i * 3 + 2], 0.0f};
                else
                    channel.values[i] = {values[i * 4], values[i * 4 + 1], values[i * 4 + 2], values[i * 4 + 3]};
                clip.duration = std::max(clip.duration, channel.times[i]);
            }
            const std::string interpolation = stringValue(member(sampler, "interpolation"), "LINEAR");
            if (interpolation != "LINEAR" && interpolation != "STEP")
                throw std::runtime_error("glTF: unterstützt werden LINEAR- und STEP-Animationen");
            channel.step = interpolation == "STEP";
            clip.channels.push_back(std::move(channel));
        }
        if (!clip.channels.empty()) output.asset.animations.push_back(std::move(clip));
    }

    return output;
}

} // namespace

ModelCpuData GltfModelImporter::load(const std::string& path) {
    return loadGltf(path);
}
