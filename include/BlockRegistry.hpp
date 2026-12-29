#pragma once

#include <algorithm>
#include <array>
#include <cstdint>
#include <memory>
#include <optional>
#include <random>
#include <stdexcept>
#include <string>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>

#include "AtlasTexture.hpp"
#include "BlockAnimation.hpp"
#include "CubeMesh.hpp"
#include "MaterialTextures.hpp"

// Controls the spatial distribution pattern used during terrain generation.
enum class GenTag {
    Mix,   // randomly distributed wherever terrain rules match (default)
    Blob,  // only appears inside 3-D noise blobs
    Vein,  // only appears inside elongated vein-shaped noise regions
};

// Describes where a block may appear during terrain generation.
struct TerrainInfo {
    float temperatureMin = -1.0f;
    float temperatureMax =  1.0f;
    int   elevationMin   = -256;
    int   elevationMax   =  255;
    int   depthMin       =    0; // 0 = surface
    int   depthMax       =  255;
    std::vector<std::string> biomes; // empty = any biome
    bool  hasGenRules      = false; // true only when at least one rule was explicitly defined
    bool  hasElevationRule = false; // true only when `elevation` key was explicitly present in data
};

// Shared terrain generation rules for a named group of blocks.
// Blocks belonging to a group inherit these rules, their own terrain field acts as a fallback.
struct BlockGroupData {
    std::string name;
    TerrainInfo terrain{};
    GenTag      genTag = GenTag::Mix;
};

struct RotateAxes {
    bool x = false;
    bool y = false;
    bool z = false;
    bool any() const { return x || y || z; }
};

enum class BlockModel {
    Cube,
    XPlane,
    HashPlane,
    Billboard,
    Custom
};

struct BlockModelConfig {
    std::string rootBone;
    int rootNode = -1;
    glm::vec3 pivot{0.0f};
    glm::vec3 handPosition{0.0f};
    glm::vec3 handRotation{0.0f};
    glm::vec3 handScale{1.0f};
    BlockAnimationSettings animation;
};

struct BlockDecayRule {
    bool enabled = false;
    struct DistanceRange {
        int min = 1;
        int max = 2;
    };
    std::optional<DistanceRange> distance;
    uint32_t delay = 0;
    std::string requiredBlockName;
    std::string requiredGroup;
    std::string replacementName;
    std::optional<uint32_t> replacementID;
    std::array<bool, 6> directions{};
    std::array<bool, 6> clearDirections{};
};

struct BlockGrowthRule {
    bool enabled = false;
    float intervalSeconds = 30.0f;
    std::optional<float> intervalMaxSeconds;
    std::string replacementName;
    std::optional<uint32_t> replacementID;
    std::vector<std::string> biomes;
};

struct BlockTemperatureRule {
    bool enabled = false;
    float temperatureMin = -1.0f;
    float temperatureMax = -0.5f;
    float delaySeconds = 30.0f;
    std::string replacementName;
    uint32_t replacementID = 0;
};

struct BlockLightEmission {
    glm::vec3 position{0.0f};
    glm::vec3 color{1.0f};
    glm::vec2 intensity{1.0f};
    glm::vec2 range{8.0f};
    std::optional<float> flickerPeriod;
};

struct BlockLayerRule {
    bool enabled = false;
    uint8_t minLayers = 1;
    uint8_t maxLayers = 1;
    uint8_t defaultLayers = 1;
    uint8_t placedLayers = 1;
    uint8_t placedMax = 1;
    uint8_t generationMin = 1;
    uint8_t generationMax = 1;

    float Height(uint8_t count) const {
        if (!enabled) return 1.0f;
        return static_cast<float>(std::clamp(count == 0 ? defaultLayers : count,
                                             minLayers, maxLayers)) / maxLayers;
    }

    uint8_t RandomPlacedLayers() const {
        if (!enabled) return 0;
        static thread_local std::mt19937 engine(std::random_device{}());
        return static_cast<uint8_t>(std::uniform_int_distribution<int>(placedLayers, placedMax)(engine));
    }
};

struct BlockData {
    uint32_t blockID = 0;
    std::string name;
    FaceTileMap faceTiles{};
    const AtlasTexture* atlas = nullptr;
    bool affectedByGravity = false;
    BlockModel model = BlockModel::Cube;
    std::string customModelPath;
    std::string customTexturePath;
    std::string customTextureFile;
    std::shared_ptr<AtlasTexture> customAtlas;
    std::string emissionTexturePath;
    std::string metallicTexturePath;
    std::string roughnessTexturePath;
    std::shared_ptr<MaterialTextures> materialTextures;
    std::optional<BlockLightEmission> emitsLight;
    std::vector<BlockModelVertex> customModelVertices;
    std::shared_ptr<const BlockAnimationModel> animatedModel;
    BlockModelConfig modelConfig;
    BlockDecayRule decay{};
    BlockGrowthRule growth{};
    BlockTemperatureRule temperatureTransform{};
    BlockLayerRule layers{};
    float friction = 1.0f;
    bool transparent = false;
    std::vector<std::string> groups;
    TerrainInfo terrain{};
    GenTag      genTag = GenTag::Mix;
    bool        hasCustomGenTag = false; // true only when gen_tag was explicitly defined
    RotateAxes  canRotate;

    const AtlasTexture& Texture(const AtlasTexture& fallback) const {
        if (!customAtlas) return fallback;
        if (customAtlas->Width() == 0 && !customAtlas->LoadMetadata(customTextureFile))
            throw std::runtime_error("Could not load custom atlas for block " + name + ": " + customTextureFile);
        return *customAtlas;
    }

    bool IsSeeThrough(const AtlasTexture& fallback) const {
        if (transparent || (model != BlockModel::Cube && model != BlockModel::Custom)) return true;
        const AtlasTexture& texture = Texture(fallback);
        if (customAtlas && model == BlockModel::Custom && !customModelVertices.empty())
            return texture.HasTransparency();
        for (const FaceTile& tile : faceTiles)
            if (texture.TileHasTransparency(tile.x, tile.y)) return true;
        return false;
    }
};

class BlockRegistry {
public:
    bool Register(const BlockData& block) {
        if (block.name.empty() || block.atlas == nullptr) {
            return false;
        }
        const bool inserted = blocks_.emplace(block.blockID, block).second;
        if (inserted) ++revision_;
        return inserted;
    }

    bool RegisterGroup(const BlockGroupData& group) {
        if (group.name.empty()) return false;
        return groups_.emplace(group.name, group).second;
    }

    void Clear() { blocks_.clear(); groups_.clear(); ++revision_; }
    std::uint64_t Revision() const { return revision_; }

    const BlockData* Get(uint32_t blockID) const {
        const auto it = blocks_.find(blockID);
        if (it == blocks_.end()) {
            return nullptr;
        }
        return &it->second;
    }

    const BlockData* GetByName(const std::string& name) const {
        for (const auto& [blockID, block] : blocks_) {
            if (block.name == name) return &block;
        }
        return nullptr;
    }

    uint32_t GetBlockID(const std::string& name) const {
        const BlockData* block = GetByName(name);
        return block ? block->blockID : 0;
    }

    const BlockGroupData* GetGroup(const std::string& name) const {
        const auto it = groups_.find(name);
        return it == groups_.end() ? nullptr : &it->second;
    }

    const std::unordered_map<uint32_t, BlockData>& Blocks() const { return blocks_; }
    const std::unordered_map<std::string, BlockGroupData>& Groups() const { return groups_; }
    uint32_t AbsoluteIDCount() const {
        uint32_t count = 0;
        for (const auto& [blockID, block] : blocks_) {
            (void)block;
            count = std::max(count, blockID + 1u);
        }
        return count;
    }

    bool ResolveReferences() {
        for (auto& [blockID, block] : blocks_) {
            if (!block.decay.requiredBlockName.empty() && !GetByName(block.decay.requiredBlockName))
                return false;
            if (!block.decay.requiredGroup.empty() && !GetGroup(block.decay.requiredGroup))
                return false;
            if (!block.decay.replacementName.empty()) {
                const BlockData* replacement = GetByName(block.decay.replacementName);
                if (!replacement) return false;
                block.decay.replacementID = replacement->blockID;
            } else if (block.decay.replacementID && !Get(*block.decay.replacementID)) {
                return false;
            }
            if (!block.growth.replacementName.empty()) {
                if (block.growth.replacementName != "OAK_TREE") {
                    const BlockData* replacement = GetByName(block.growth.replacementName);
                    if (!replacement) return false;
                    block.growth.replacementID = replacement->blockID;
                }
            } else if (block.growth.replacementID && !Get(*block.growth.replacementID)) {
                return false;
            }
            (void)blockID;
        }
        return true;
    }

private:
    std::uint64_t revision_ = 0;
    std::unordered_map<uint32_t, BlockData> blocks_;
    std::unordered_map<std::string, BlockGroupData> groups_;
};
