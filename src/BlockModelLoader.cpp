#include "BlockModelLoader.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <functional>
#include <limits>
#include <string>
#include <vector>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/quaternion.hpp>

#define TINYGLTF_NO_STB_IMAGE_WRITE
#define TINYGLTF_IMPLEMENTATION
#include <tiny_gltf.h>

namespace {
bool ReadFloatAccessor(const tinygltf::Model& model, int accessorIndex, int expectedType,
                       std::vector<float>& values) {
    if (accessorIndex < 0 || accessorIndex >= static_cast<int>(model.accessors.size())) return false;
    const tinygltf::Accessor& accessor = model.accessors[static_cast<size_t>(accessorIndex)];
    if (accessor.type != expectedType || accessor.bufferView < 0 ||
        accessor.bufferView >= static_cast<int>(model.bufferViews.size()) ||
        accessor.sparse.isSparse) return false;

    const tinygltf::BufferView& view = model.bufferViews[static_cast<size_t>(accessor.bufferView)];
    if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size())) return false;
    const tinygltf::Buffer& buffer = model.buffers[static_cast<size_t>(view.buffer)];
    const int componentBytes = tinygltf::GetComponentSizeInBytes(accessor.componentType);
    const int componentCount = tinygltf::GetNumComponentsInType(accessor.type);
    const int stride = accessor.ByteStride(view);
    if (componentBytes <= 0 || componentCount <= 0 || stride < componentBytes * componentCount ||
        accessor.count > (std::numeric_limits<size_t>::max)() /
            static_cast<size_t>(componentCount)) return false;

    const size_t start = static_cast<size_t>(view.byteOffset) + accessor.byteOffset;
    const size_t byteCount = static_cast<size_t>(componentBytes * componentCount);
    if (view.byteOffset > buffer.data.size() ||
        view.byteLength > buffer.data.size() - static_cast<size_t>(view.byteOffset) ||
        accessor.byteOffset > view.byteLength || byteCount > view.byteLength - accessor.byteOffset ||
        (accessor.count > 1 &&
         accessor.count - 1 > (view.byteLength - accessor.byteOffset - byteCount) /
                              static_cast<size_t>(stride))) return false;

    values.resize(accessor.count * static_cast<size_t>(componentCount));
    for (size_t element = 0; element < accessor.count; ++element) {
        const unsigned char* source = buffer.data.data() + start + element * static_cast<size_t>(stride);
        for (int component = 0; component < componentCount; ++component) {
            const unsigned char* data = source + static_cast<size_t>(component * componentBytes);
            float value = 0.0f;
            switch (accessor.componentType) {
                case TINYGLTF_COMPONENT_TYPE_FLOAT:
                    std::memcpy(&value, data, sizeof(value));
                    break;
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE: {
                    const auto raw = *data;
                    value = accessor.normalized ? raw / 255.0f : static_cast<float>(raw);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
                    uint16_t raw;
                    std::memcpy(&raw, data, sizeof(raw));
                    value = accessor.normalized ? raw / 65535.0f : static_cast<float>(raw);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_BYTE: {
                    int8_t raw;
                    std::memcpy(&raw, data, sizeof(raw));
                    value = accessor.normalized ? std::max(raw / 127.0f, -1.0f) : static_cast<float>(raw);
                    break;
                }
                case TINYGLTF_COMPONENT_TYPE_SHORT: {
                    int16_t raw;
                    std::memcpy(&raw, data, sizeof(raw));
                    value = accessor.normalized ? std::max(raw / 32767.0f, -1.0f) : static_cast<float>(raw);
                    break;
                }
                default:
                    return false;
            }
            if (!std::isfinite(value)) return false;
            values[element * static_cast<size_t>(componentCount) + static_cast<size_t>(component)] = value;
        }
    }
    return true;
}

bool ReadIndices(const tinygltf::Model& model, int accessorIndex, size_t vertexCount,
                 std::vector<uint32_t>& indices) {
    if (accessorIndex < 0 || accessorIndex >= static_cast<int>(model.accessors.size())) return false;
    const tinygltf::Accessor& accessor = model.accessors[static_cast<size_t>(accessorIndex)];
    if (accessor.type != TINYGLTF_TYPE_SCALAR || accessor.bufferView < 0 ||
        accessor.bufferView >= static_cast<int>(model.bufferViews.size()) || accessor.sparse.isSparse)
        return false;
    const tinygltf::BufferView& view = model.bufferViews[static_cast<size_t>(accessor.bufferView)];
    if (view.buffer < 0 || view.buffer >= static_cast<int>(model.buffers.size())) return false;
    const tinygltf::Buffer& buffer = model.buffers[static_cast<size_t>(view.buffer)];
    const int componentBytes = tinygltf::GetComponentSizeInBytes(accessor.componentType);
    const int stride = accessor.ByteStride(view);
    if (stride < componentBytes || componentBytes <= 0) return false;
    const size_t start = static_cast<size_t>(view.byteOffset) + accessor.byteOffset;
    if (view.byteOffset > buffer.data.size() ||
        view.byteLength > buffer.data.size() - static_cast<size_t>(view.byteOffset) ||
        accessor.byteOffset > view.byteLength ||
        static_cast<size_t>(componentBytes) > view.byteLength - accessor.byteOffset ||
        (accessor.count > 1 &&
         accessor.count - 1 > (view.byteLength - accessor.byteOffset -
                               static_cast<size_t>(componentBytes)) / static_cast<size_t>(stride)))
        return false;

    indices.resize(accessor.count);
    for (size_t i = 0; i < accessor.count; ++i) {
        const unsigned char* data = buffer.data.data() + start + i * static_cast<size_t>(stride);
        switch (accessor.componentType) {
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE:
                indices[i] = *data;
                break;
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT: {
                uint16_t value;
                std::memcpy(&value, data, sizeof(value));
                indices[i] = value;
                break;
            }
            case TINYGLTF_COMPONENT_TYPE_UNSIGNED_INT:
                std::memcpy(&indices[i], data, sizeof(uint32_t));
                break;
            default:
                return false;
        }
        if (indices[i] >= vertexCount) return false;
    }
    return true;
}

glm::mat4 NodeTransform(const tinygltf::Node& node) {
    if (node.matrix.size() == 16) {
        glm::mat4 matrix(1.0f);
        for (int column = 0; column < 4; ++column)
            for (int row = 0; row < 4; ++row)
                matrix[column][row] = static_cast<float>(node.matrix[static_cast<size_t>(column * 4 + row)]);
        return matrix;
    }

    glm::vec3 translation(0.0f);
    if (node.translation.size() == 3)
        translation = glm::vec3(static_cast<float>(node.translation[0]),
                                static_cast<float>(node.translation[1]),
                                static_cast<float>(node.translation[2]));
    glm::quat rotation(1.0f, 0.0f, 0.0f, 0.0f);
    if (node.rotation.size() == 4)
        rotation = glm::normalize(glm::quat(static_cast<float>(node.rotation[3]),
                                            static_cast<float>(node.rotation[0]),
                                            static_cast<float>(node.rotation[1]),
                                            static_cast<float>(node.rotation[2])));
    glm::vec3 scale(1.0f);
    if (node.scale.size() == 3)
        scale = glm::vec3(static_cast<float>(node.scale[0]),
                          static_cast<float>(node.scale[1]),
                          static_cast<float>(node.scale[2]));
    return glm::translate(glm::mat4(1.0f), translation) * glm::mat4_cast(rotation) *
           glm::scale(glm::mat4(1.0f), scale);
}

bool AppendMesh(const tinygltf::Model& model, int meshIndex, const glm::mat4& transform,
                std::vector<BlockModelVertex>& vertices, std::string& error,
                BlockAnimationModel* animated = nullptr, int nodeIndex = -1, int skinIndex = -1) {
    if (meshIndex < 0 || meshIndex >= static_cast<int>(model.meshes.size())) {
        error = "glTF node references an invalid mesh.";
        return false;
    }
    const tinygltf::Mesh& mesh = model.meshes[static_cast<size_t>(meshIndex)];
    for (const tinygltf::Primitive& primitive : mesh.primitives) {
        if (animated && !primitive.targets.empty()) {
            error = "Animated block morph targets are not supported.";
            return false;
        }
        const auto positionAttribute = primitive.attributes.find("POSITION");
        if (positionAttribute == primitive.attributes.end()) {
            error = "glTF block model primitive has no POSITION attribute.";
            return false;
        }
        std::vector<float> positions;
        if (!ReadFloatAccessor(model, positionAttribute->second, TINYGLTF_TYPE_VEC3, positions)) {
            error = "Invalid glTF block model POSITION accessor.";
            return false;
        }
        const size_t vertexCount = positions.size() / 3;
        if (vertexCount < 3) {
            error = "glTF block model primitive has fewer than three vertices.";
            return false;
        }

        std::vector<float> normals;
        const auto normalAttribute = primitive.attributes.find("NORMAL");
        if (normalAttribute != primitive.attributes.end() &&
            !ReadFloatAccessor(model, normalAttribute->second, TINYGLTF_TYPE_VEC3, normals)) {
            error = "Invalid glTF block model NORMAL accessor.";
            return false;
        }
        if (!normals.empty() && normals.size() != positions.size()) {
            error = "glTF block model NORMAL count does not match POSITION count.";
            return false;
        }

        std::vector<float> uvs(vertexCount * 2, 0.0f);
        const auto uvAttribute = primitive.attributes.find("TEXCOORD_0");
        if (uvAttribute != primitive.attributes.end() &&
            !ReadFloatAccessor(model, uvAttribute->second, TINYGLTF_TYPE_VEC2, uvs)) {
            error = "Invalid glTF block model TEXCOORD_0 accessor.";
            return false;
        }
        if (uvs.size() != vertexCount * 2) {
            error = "glTF block model TEXCOORD_0 count does not match POSITION count.";
            return false;
        }
        std::vector<float> joints, weights;
        if (animated && skinIndex < 0 &&
            (primitive.attributes.count("JOINTS_0") || primitive.attributes.count("WEIGHTS_0") ||
             primitive.attributes.count("JOINTS_1") || primitive.attributes.count("WEIGHTS_1"))) {
            error = "Animated block has skin attributes on a node without a skin.";
            return false;
        }
        if (animated && skinIndex >= 0) {
            const auto jointAttribute = primitive.attributes.find("JOINTS_0");
            const auto weightAttribute = primitive.attributes.find("WEIGHTS_0");
            if (skinIndex >= static_cast<int>(model.skins.size()) ||
                jointAttribute == primitive.attributes.end() || weightAttribute == primitive.attributes.end() ||
                primitive.attributes.count("JOINTS_1") || primitive.attributes.count("WEIGHTS_1") ||
                !ReadFloatAccessor(model, jointAttribute->second, TINYGLTF_TYPE_VEC4, joints) ||
                !ReadFloatAccessor(model, weightAttribute->second, TINYGLTF_TYPE_VEC4, weights) ||
                joints.size() != vertexCount * 4 || weights.size() != vertexCount * 4) {
                error = "Animated block skin requires valid JOINTS_0 and WEIGHTS_0 attributes.";
                return false;
            }
            const auto& jointAccessor = model.accessors[static_cast<size_t>(jointAttribute->second)];
            if (jointAccessor.normalized ||
                (jointAccessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE &&
                 jointAccessor.componentType != TINYGLTF_COMPONENT_TYPE_UNSIGNED_SHORT)) {
                error = "Animated block joint indices must be unnormalized unsigned bytes or shorts.";
                return false;
            }
        }

        std::vector<uint32_t> indices;
        if (primitive.indices >= 0) {
            if (!ReadIndices(model, primitive.indices, vertexCount, indices)) {
                error = "Invalid glTF block model index accessor.";
                return false;
            }
        } else {
            indices.resize(vertexCount);
            for (size_t i = 0; i < vertexCount; ++i) indices[i] = static_cast<uint32_t>(i);
        }

        std::vector<std::array<uint32_t, 3>> triangles;
        const int mode = primitive.mode < 0 ? TINYGLTF_MODE_TRIANGLES : primitive.mode;
        if (mode == TINYGLTF_MODE_TRIANGLES) {
            if (indices.size() % 3 != 0) {
                error = "glTF block model triangle list has an incomplete triangle.";
                return false;
            }
            for (size_t i = 0; i < indices.size(); i += 3)
                triangles.push_back({indices[i], indices[i + 1], indices[i + 2]});
        } else if (mode == TINYGLTF_MODE_TRIANGLE_STRIP) {
            for (size_t i = 2; i < indices.size(); ++i) {
                if (i % 2 == 0) triangles.push_back({indices[i - 2], indices[i - 1], indices[i]});
                else triangles.push_back({indices[i - 1], indices[i - 2], indices[i]});
            }
        } else if (mode == TINYGLTF_MODE_TRIANGLE_FAN) {
            for (size_t i = 2; i < indices.size(); ++i)
                triangles.push_back({indices[0], indices[i - 1], indices[i]});
        } else {
            error = "glTF block models support triangle, triangle-strip, and triangle-fan primitives.";
            return false;
        }

        const glm::mat3 transform3(transform);
        const float determinant = glm::determinant(transform3);
        const glm::mat3 normalTransform = std::abs(determinant) > 1e-12f
            ? glm::transpose(glm::inverse(transform3)) : glm::mat3(1.0f);
        for (const auto& triangle : triangles) {
            glm::vec3 positionsWorld[3];
            glm::vec3 positionsLocal[3];
            for (int corner = 0; corner < 3; ++corner) {
                const size_t index = triangle[static_cast<size_t>(corner)];
                const size_t offset = index * 3;
                positionsLocal[corner] = {positions[offset], positions[offset + 1], positions[offset + 2]};
                positionsWorld[corner] = glm::vec3(transform *
                    glm::vec4(positions[offset], positions[offset + 1], positions[offset + 2], 1.0f));
            }
            const glm::vec3 faceNormalRaw = glm::cross(
                positionsWorld[1] - positionsWorld[0], positionsWorld[2] - positionsWorld[0]);
            const glm::vec3 faceNormal = glm::dot(faceNormalRaw, faceNormalRaw) > 1e-12f
                ? glm::normalize(faceNormalRaw) : glm::vec3(0.0f, 1.0f, 0.0f);
            const glm::vec3 localFaceRaw = glm::cross(positionsLocal[1] - positionsLocal[0],
                                                     positionsLocal[2] - positionsLocal[0]);
            const glm::vec3 localFace = glm::dot(localFaceRaw, localFaceRaw) > 1e-12f
                ? glm::normalize(localFaceRaw) : glm::vec3(0, 1, 0);
            for (int corner = 0; corner < 3; ++corner) {
                const size_t index = triangle[static_cast<size_t>(corner)];
                glm::vec3 normal = faceNormal;
                if (!normals.empty()) {
                    const size_t offset = index * 3;
                    const glm::vec3 source(normals[offset], normals[offset + 1], normals[offset + 2]);
                    const glm::vec3 transformed = normalTransform * source;
                    if (glm::dot(transformed, transformed) > 1e-12f) normal = glm::normalize(transformed);
                }
                vertices.push_back({positionsWorld[corner], normal,
                                    glm::vec2(uvs[index * 2], uvs[index * 2 + 1])});
                if (animated) {
                    BlockAnimationModel::Vertex vertex;
                    vertex.position = positionsLocal[corner];
                    vertex.normal = normals.empty() ? localFace :
                        glm::vec3(normals[index * 3], normals[index * 3 + 1], normals[index * 3 + 2]);
                    vertex.uv = {uvs[index * 2], uvs[index * 2 + 1]};
                    vertex.node = nodeIndex;
                    vertex.skin = skinIndex;
                    if (skinIndex >= 0) {
                        float total = 0.0f;
                        for (int j = 0; j < 4; ++j) {
                            const float joint = joints[index * 4 + j], weight = weights[index * 4 + j];
                            if (joint < 0 || joint != std::floor(joint) ||
                                joint >= static_cast<float>(model.skins[static_cast<size_t>(skinIndex)].joints.size()) ||
                                weight < 0) {
                                error = "Animated block skin has invalid joint indices or weights.";
                                return false;
                            }
                            vertex.joints[j] = static_cast<int>(joint);
                            vertex.weights[j] = weight;
                            total += weight;
                        }
                        if (!std::isfinite(total) || total <= 1e-8f) {
                            error = "Animated block skin has zero or invalid vertex weights.";
                            return false;
                        }
                        vertex.weights /= total;
                    }
                    animated->vertices.push_back(vertex);
                }
            }
        }
    }
    return true;
}

bool LoadAnimations(const tinygltf::Model& source, BlockAnimationModel& target, std::string& error) {
    target.skins.resize(source.skins.size());
    for (std::size_t i = 0; i < source.skins.size(); ++i) {
        const auto& skin = source.skins[i];
        auto& dst = target.skins[i];
        dst.joints = skin.joints;
        dst.inverseBind.assign(skin.joints.size(), glm::mat4(1.0f));
        if (skin.joints.empty()) {
            error = "Animated block skin has no joints.";
            return false;
        }
        for (int joint : skin.joints)
            if (joint < 0 || joint >= static_cast<int>(target.nodes.size()) ||
                !target.nodes[static_cast<std::size_t>(joint)].inScene) {
                error = "Animated block skin references a joint outside its scene.";
                return false;
            }
        if (skin.inverseBindMatrices >= 0) {
            std::vector<float> matrices;
            if (!ReadFloatAccessor(source, skin.inverseBindMatrices, TINYGLTF_TYPE_MAT4, matrices) ||
                matrices.size() != skin.joints.size() * 16) {
                error = "Animated block has invalid inverse bind matrices.";
                return false;
            }
            for (std::size_t j = 0; j < skin.joints.size(); ++j)
                for (int column = 0; column < 4; ++column)
                    for (int row = 0; row < 4; ++row)
                        dst.inverseBind[j][column][row] = matrices[j * 16 + column * 4 + row];
        }
    }
    for (std::size_t i = 0; i < source.animations.size(); ++i) {
        const auto& animation = source.animations[i];
        const std::string name = animation.name.empty() ? "clip_" + std::to_string(i) : animation.name;
        BlockAnimationModel::Clip clip;
        for (const auto& channel : animation.channels) {
            if (channel.target_node < 0 || channel.target_node >= static_cast<int>(target.nodes.size()) ||
                !target.nodes[static_cast<std::size_t>(channel.target_node)].inScene ||
                target.nodes[static_cast<std::size_t>(channel.target_node)].usesMatrix ||
                channel.sampler < 0 || channel.sampler >= static_cast<int>(animation.samplers.size())) {
                error = "Animated block has an invalid animation target or sampler.";
                return false;
            }
            BlockAnimationModel::Channel dst;
            dst.node = channel.target_node;
            int type = TINYGLTF_TYPE_VEC3;
            if (channel.target_path == "translation") dst.path = BlockAnimationModel::Path::Translation;
            else if (channel.target_path == "scale") dst.path = BlockAnimationModel::Path::Scale;
            else if (channel.target_path == "rotation") {
                dst.path = BlockAnimationModel::Path::Rotation;
                type = TINYGLTF_TYPE_VEC4;
            } else {
                error = "Animated block supports translation, rotation, and scale channels.";
                return false;
            }
            for (const auto& existing : clip.channels)
                if (existing.node == dst.node && existing.path == dst.path) {
                    error = "Animated block clip has duplicate channels.";
                    return false;
                }
            const auto& sampler = animation.samplers[static_cast<std::size_t>(channel.sampler)];
            if (sampler.interpolation.empty() || sampler.interpolation == "LINEAR")
                dst.interpolation = BlockAnimationModel::Interpolation::Linear;
            else if (sampler.interpolation == "STEP")
                dst.interpolation = BlockAnimationModel::Interpolation::Step;
            else if (sampler.interpolation == "CUBICSPLINE")
                dst.interpolation = BlockAnimationModel::Interpolation::CubicSpline;
            else {
                error = "Animated block uses an unsupported interpolation mode.";
                return false;
            }
            std::vector<float> values;
            if (!ReadFloatAccessor(source, sampler.input, TINYGLTF_TYPE_SCALAR, dst.times) ||
                !ReadFloatAccessor(source, sampler.output, type, values) || dst.times.empty()) {
                error = "Animated block has invalid keyframe accessors.";
                return false;
            }
            const std::size_t width = type == TINYGLTF_TYPE_VEC4 ? 4 : 3;
            const std::size_t multiplier = dst.interpolation == BlockAnimationModel::Interpolation::CubicSpline ? 3 : 1;
            if (values.size() != dst.times.size() * width * multiplier || dst.times.front() < 0) {
                error = "Animated block keyframe counts do not match.";
                return false;
            }
            for (std::size_t j = 1; j < dst.times.size(); ++j)
                if (dst.times[j] <= dst.times[j - 1]) {
                    error = "Animated block keyframe times must increase.";
                    return false;
                }
            clip.duration = std::max(clip.duration, dst.times.back());
            for (std::size_t j = 0; j < values.size(); j += width)
                dst.values.emplace_back(values[j], values[j + 1], values[j + 2],
                                        width == 4 ? values[j + 3] : 0.0f);
            if (dst.path == BlockAnimationModel::Path::Rotation) {
                for (std::size_t j = 0; j < dst.times.size(); ++j) {
                    const auto& value = dst.values[multiplier == 3 ? j * 3 + 1 : j];
                    if (glm::dot(value, value) < 1e-12f) {
                        error = "Animated block has an invalid rotation keyframe.";
                        return false;
                    }
                }
            }
            clip.channels.push_back(std::move(dst));
        }
        if (clip.channels.empty() || !target.clips.emplace(name, std::move(clip)).second) {
            error = "Animated block clips must have channels and unique names.";
            return false;
        }
    }
    return true;
}
}

bool LoadBlockModel(const std::string& path, std::vector<BlockModelVertex>& vertices,
                    std::string& error, std::vector<BlockModelNode>* nodes, bool* hasAnimations,
                    std::shared_ptr<const BlockAnimationModel>* animation) {
    tinygltf::TinyGLTF loader;
    tinygltf::Model model;
    std::string warning;
    loader.SetImageLoader(
        [](tinygltf::Image* image, const int, std::string*, std::string*, int, int,
           const unsigned char*, int, void*) {
            if (image) {
                image->width = 1;
                image->height = 1;
                image->component = 4;
                image->bits = 8;
                image->pixel_type = TINYGLTF_COMPONENT_TYPE_UNSIGNED_BYTE;
                image->image.assign({255, 255, 255, 255});
            }
            return true;
        },
        nullptr);
    const std::string extension = path.size() >= 4 ? path.substr(path.size() - 4) : std::string{};
    const bool loaded = extension == ".glb"
        ? loader.LoadBinaryFromFile(&model, &error, &warning, path)
        : loader.LoadASCIIFromFile(&model, &error, &warning, path);
    if (!loaded) return false;
    if (model.meshes.empty()) {
        error = "glTF block model contains no meshes.";
        return false;
    }

    std::vector<BlockModelVertex> loadedVertices;
    std::vector<BlockModelNode> loadedNodes;
    std::shared_ptr<BlockAnimationModel> animated;
    if (!model.animations.empty() && animation) {
        animated = std::make_shared<BlockAnimationModel>();
        animated->nodes.resize(model.nodes.size());
    }
    std::vector<bool> visited(model.nodes.size(), false);
    std::function<bool(int, const glm::mat4&)> visitNode =
        [&](int nodeIndex, const glm::mat4& parentTransform) {
            if (nodeIndex < 0 || nodeIndex >= static_cast<int>(model.nodes.size())) {
                error = "glTF block model scene references an invalid node.";
                return false;
            }
            if (visited[static_cast<size_t>(nodeIndex)]) {
                error = "glTF block model node hierarchy contains a cycle or duplicate reference.";
                return false;
            }
            visited[static_cast<size_t>(nodeIndex)] = true;
            const tinygltf::Node& node = model.nodes[static_cast<size_t>(nodeIndex)];
            if (animated) {
                const auto validComponents = [](const std::vector<double>& values, std::size_t count) {
                    if (!values.empty() && values.size() != count) return false;
                    for (double value : values)
                        if (!std::isfinite(value) ||
                            std::abs(value) > (std::numeric_limits<float>::max)()) return false;
                    return true;
                };
                if (!validComponents(node.matrix, 16) || !validComponents(node.translation, 3) ||
                    !validComponents(node.rotation, 4) || !validComponents(node.scale, 3) ||
                    (!node.matrix.empty() && (!node.translation.empty() || !node.rotation.empty() ||
                                              !node.scale.empty()))) {
                    error = "Animated block has an invalid node transform.";
                    return false;
                }
            }
            const glm::mat4 transform = parentTransform * NodeTransform(node);
            if (animated) {
                auto& target = animated->nodes[static_cast<size_t>(nodeIndex)];
                target.inScene = true;
                target.usesMatrix = node.matrix.size() == 16;
                target.matrix = NodeTransform(node);
                if (node.translation.size() == 3)
                    target.translation = glm::vec3(node.translation[0], node.translation[1], node.translation[2]);
                if (node.rotation.size() == 4) {
                    const glm::quat rotation(node.rotation[3], node.rotation[0], node.rotation[1], node.rotation[2]);
                    const float length = glm::length(rotation);
                    if (!std::isfinite(length) || length < 1e-8f) {
                        error = "Animated block has an invalid node rotation.";
                        return false;
                    }
                    target.rotation = rotation / length;
                }
                if (node.scale.size() == 3)
                    target.scale = glm::vec3(node.scale[0], node.scale[1], node.scale[2]);
                for (int child : node.children) {
                    if (child < 0 || child >= static_cast<int>(model.nodes.size())) {
                        error = "Animated block has an invalid child node.";
                        return false;
                    }
                    animated->nodes[static_cast<size_t>(child)].parent = nodeIndex;
                }
            }
            if (!node.name.empty())
                loadedNodes.push_back({node.name, glm::vec3(transform * glm::vec4(0, 0, 0, 1)), nodeIndex});
            if (node.mesh >= 0 && !AppendMesh(model, node.mesh, transform, loadedVertices, error,
                                               animated.get(), nodeIndex, node.skin))
                return false;
            for (int child : node.children)
                if (!visitNode(child, transform)) return false;
            return true;
        };

    if (model.nodes.empty()) {
        for (size_t mesh = 0; mesh < model.meshes.size(); ++mesh)
            if (!AppendMesh(model, static_cast<int>(mesh), glm::mat4(1.0f), loadedVertices, error,
                            animated.get()))
                return false;
    } else {
        int sceneIndex = model.defaultScene;
        if (sceneIndex < 0 && !model.scenes.empty()) sceneIndex = 0;
        std::vector<int> roots;
        if (sceneIndex >= 0 && sceneIndex < static_cast<int>(model.scenes.size())) {
            roots = model.scenes[static_cast<size_t>(sceneIndex)].nodes;
        } else {
            std::vector<bool> isChild(model.nodes.size(), false);
            for (const tinygltf::Node& node : model.nodes)
                for (int child : node.children)
                    if (child >= 0 && child < static_cast<int>(isChild.size()))
                        isChild[static_cast<size_t>(child)] = true;
            for (size_t i = 0; i < isChild.size(); ++i)
                if (!isChild[i]) roots.push_back(static_cast<int>(i));
        }
        for (int root : roots)
            if (!visitNode(root, glm::mat4(1.0f))) return false;
    }

    if (loadedVertices.empty() || loadedVertices.size() % 3 != 0) {
        error = "glTF block model contains no triangle geometry.";
        return false;
    }
    if (animated && !LoadAnimations(model, *animated, error)) return false;
    vertices = std::move(loadedVertices);
    if (nodes) *nodes = std::move(loadedNodes);
    if (hasAnimations) *hasAnimations = !model.animations.empty();
    if (animation) *animation = std::move(animated);
    return true;
}
