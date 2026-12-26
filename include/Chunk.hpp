#pragma once

#include <array>
#include <cstdint>
#include <functional>
#include <optional>
#include <vector>

#include <glm/glm.hpp>
#include <SDL3/SDL_opengl.h>

#include "AtlasTexture.hpp"
#include "BlockRegistry.hpp"
#include "CubeMesh.hpp"

class Shader;
class TransparentRenderQueue;

// A fixed 16×16×16 region of blocks that share a single combined GPU mesh.
class Chunk {
public:
    static constexpr int kSize = 16;

    Chunk() = default;
    ~Chunk();

    Chunk(const Chunk&) = delete;
    Chunk& operator=(const Chunk&) = delete;

    bool HasBlock(int lx, int ly, int lz) const;
    uint32_t GetBlockID(int lx, int ly, int lz) const;
    uint8_t GetBlockRotation(int lx, int ly, int lz) const;
    uint8_t GetBlockLayers(int lx, int ly, int lz) const;
    void SetBlock(int lx, int ly, int lz, uint32_t blockID, uint8_t rotation = 0, uint8_t layers = 0);
    bool SetBlockLayers(int lx, int ly, int lz, uint8_t layers);
    bool RemoveBlock(int lx, int ly, int lz);

    void MarkDirty() { dirty_ = true; }
    bool IsDirty() const { return dirty_; }

    struct Neighbor {
        uint32_t blockID;
        uint8_t layers;
    };

    bool RebuildMesh(glm::ivec3 chunkOrigin, const AtlasTexture& atlas, const BlockRegistry& registry,
                     const std::function<std::optional<Neighbor>(glm::ivec3)>& neighborAtWorld,
                     const std::function<const std::vector<BlockModelVertex>*(glm::ivec3)>& animationAtWorld = {});

    void DrawOpaque(Shader& shader, int lightOffset = -1, int lightCount = 0,
                    bool bindMaterials = true) const;
    void DrawCutout(Shader& shader, int lightOffset = -1, int lightCount = 0,
                    bool bindMaterials = true) const;
    bool HasCutoutFaces() const { return cutoutIndexCount_ > 0; }
    void DrawShadow(Shader& shader) const;
    void DrawWireframe() const;
    void QueueTransparentFaces(TransparentRenderQueue& queue, Shader& shader, glm::ivec3 origin,
                               int lightOffset = -1, int lightCount = 0) const;

    // Iterate every set block: callback(localX, localY, localZ, blockID, rotation)
    template<typename Ft>
    void ForEachBlock(const Ft& callback) const{
        for (int lx = 0; lx < kSize; ++lx)
        for (int ly = 0; ly < kSize; ++ly)
        for (int lz = 0; lz < kSize; ++lz) {
            if (blocks_[lx][ly][lz].exists) {
                callback(lx, ly, lz, blocks_[lx][ly][lz].blockID, blocks_[lx][ly][lz].rotation);
            }
        }
    }

    bool IsEmpty() const { return blockCount_ == 0; }
    int BlockCount() const { return blockCount_; }
    int IndexCount() const { return indexCount_; }
    glm::vec3 MeshMin() const { return meshMin_; }
    glm::vec3 MeshMax() const { return meshMax_; }
    bool CanCullLights() const { return canCullLights_; }

private:
    bool EnsureGPUResources();
    static bool LoadGLFunctions();

    struct CellData {
        bool     exists   = false;
        uint32_t blockID  = 0;
        uint8_t  rotation = 0;
        uint8_t  layers = 0;
    };

    CellData blocks_[kSize][kSize][kSize]{};
    int blockCount_ = 0;
    // Whether or not a chunk needs to be validated
    bool dirty_ = false;
    bool canCullLights_ = false;

    GLuint vao_ = 0;
    GLuint vbo_ = 0;
    GLuint ebo_ = 0;
    int indexCount_ = 0;
    int opaqueIndexCount_ = 0;
    int cutoutIndexCount_ = 0;
    glm::vec3 meshMin_{0.0f};
    glm::vec3 meshMax_{0.0f};
    struct MaterialBatch {
        std::shared_ptr<AtlasTexture> ownedAtlas;
        const AtlasTexture* atlas;
        std::shared_ptr<MaterialTextures> maps;
        bool nativeUV;
        bool cullLights;
        size_t opaqueOffset;
        GLsizei opaqueCount;
        size_t cutoutOffset;
        GLsizei cutoutCount;
    };
    std::vector<MaterialBatch> materials_;
    struct TransparentFace {
        glm::vec3 center;
        glm::vec3 normal;
        size_t indexOffset;
        GLsizei indexCount;
        size_t material;
    };
    std::vector<TransparentFace> transparentFaces_;
};
