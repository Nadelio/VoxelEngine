#pragma once

#include <functional>

#include "Lighting.hpp"
#include "Shader.hpp"

struct ShadowGeometryVersion {
    std::uint64_t grid;
    std::uint64_t registry;
    std::uint64_t atlas;
    std::uint64_t animations = 0;

    bool operator==(const ShadowGeometryVersion& other) const {
        return grid == other.grid && registry == other.registry && atlas == other.atlas &&
               animations == other.animations;
    }
};

struct DynamicShadowVersion {
    std::uint64_t player;
    std::uint64_t fallingBlocks;
    bool playerVisible;

    bool operator==(const DynamicShadowVersion& other) const {
        return player == other.player && fallingBlocks == other.fallingBlocks &&
               playerVisible == other.playerVisible;
    }
};

// Geometry submission is supplied by the caller, not coupled to Grid or entities.
class LightingRenderer {
public:
    ~LightingRenderer();
    LightingRenderer() = default;
    LightingRenderer(const LightingRenderer&) = delete;
    LightingRenderer& operator=(const LightingRenderer&) = delete;

    void RenderShadows(const LightingFrame& frame,
                       const std::function<void(const glm::mat4&)>& drawGeometry);
    // Allocate during world loading so ordinary emitter placement needs no texture growth.
    void ReserveShadows(std::size_t count);
    // An optional spatial filter limits mesh invalidation; registry/atlas changes remain global.
    void RenderCachedShadows(const LightingFrame& frame, ShadowGeometryVersion version,
                             DynamicShadowVersion dynamicVersion,
                             const std::function<void(const glm::mat4&)>& drawStaticGeometry,
                             const std::function<void(const glm::mat4&)>& drawDynamicGeometry,
                             const std::function<bool(const PointLight&)>& dynamicMayAffect,
                             const std::function<bool(const PointLight&, ShadowGeometryVersion)>& staticMayHaveChanged = {});
    void Apply(const Shader& shader, const LightingFrame& frame) const;
    static void ApplyUnlit(const Shader& shader);
    void SetSkylight(GLuint pageTexture, GLuint lightTexture) {
        skyPageTexture_ = pageTexture;
        skyLightTexture_ = lightTexture;
    }
    static void AppendAffectingLights(const LightingFrame& frame, glm::vec3 min, glm::vec3 max,
                                      std::vector<std::uint32_t>& indices);
    void UploadChunkLightIndices(const std::vector<std::uint32_t>& indices) const;
    std::size_t ChunkLightIndexCapacity() const;

private:
    void EnsureResources(std::size_t count, bool dynamic);
    void RenderShadowPasses(const LightingFrame& frame, const ShadowGeometryVersion* version,
                            const DynamicShadowVersion* dynamicVersion,
                            const std::function<void(const glm::mat4&)>& drawStaticGeometry,
                            const std::function<void(const glm::mat4&)>* drawDynamicGeometry,
                            const std::function<bool(const PointLight&)>* dynamicMayAffect,
                            const std::function<bool(const PointLight&, ShadowGeometryVersion)>* staticMayHaveChanged);
    GLuint framebuffer_ = 0;
    GLuint shadowMaps_ = 0;
    GLuint dynamicShadowMaps_ = 0;
    mutable GLuint lightBuffer_ = 0;
    mutable GLuint lightTexture_ = 0;
    mutable GLuint chunkLightBuffer_ = 0;
    mutable GLuint chunkLightTexture_ = 0;
    GLuint skyPageTexture_ = 0;
    GLuint skyLightTexture_ = 0;
    std::size_t shadowCapacity_ = 0;
    std::size_t dynamicShadowCapacity_ = 0;
    std::vector<LightEntry> renderedLights_;
    std::vector<bool> shadowReady_;
    std::vector<int> shadowSlots_;
    std::vector<bool> staticShadowReady_;
    std::vector<bool> dynamicShadowReady_;
    ShadowGeometryVersion staticVersion_{};
    bool staticVersionValid_ = false;
    DynamicShadowVersion dynamicVersion_{};
    bool dynamicVersionValid_ = false;
    bool dynamicShadows_ = false;
    int shadowMapSize_ = 512;
};
