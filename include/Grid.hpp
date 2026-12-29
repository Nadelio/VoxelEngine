#pragma once

#include <functional>
#include <deque>
#include <memory>
#include <optional>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/glm.hpp>

#include "AtlasTexture.hpp"
#include "BlockRegistry.hpp"
#include "Camera.hpp"
#include "Chunk.hpp"
#include "CubeMesh.hpp"
#include "Shader.hpp"

class TransparentRenderQueue;
class LightingRenderer;
struct LightingFrame;

// A voxel grid backed by 16×16×16 chunks, each sharing one combined GPU mesh.
class Grid {
    struct IVec3Hash {
        size_t operator()(const glm::ivec3& v) const noexcept;
    };
public:
    explicit Grid(const BlockRegistry* registry = nullptr) : registry_(registry) {}

    Grid(const Grid&) = delete;
    Grid& operator=(const Grid&) = delete;

    // Add a block at integer grid coordinates (x, y, z) using a registered block ID.
    // Returns false if a block already exists there.
    bool AddBlock(int x, int y, int z, uint32_t blockID, uint8_t rotation = 0, uint8_t layers = 0);

    // Faster bulk variant for world generation and file loading.
    // Skips the existence check and per-block neighbor dirty-marking.
    // The caller must ensure RebuildVisibility() is called afterward.
    void AddBlockBulk(int x, int y, int z, uint32_t blockID, uint8_t rotation = 0, uint8_t layers = 0);
    uint8_t GetBlockLayers(glm::ivec3 pos) const;
    bool SetBlockLayers(glm::ivec3 pos, uint8_t layers);
    bool IncrementBlockLayers(glm::ivec3 pos, uint32_t blockID);

    void SetRegistry(const BlockRegistry* registry);
    const BlockRegistry* GetRegistry() const { return registry_; }

    // Remove the block at the given grid position. Returns false if no block exists there.
    bool RemoveBlock(glm::ivec3 pos);

    // Remove all blocks and free their GPU resources.
    void Clear();

    // Call once per render frame, before shadow passes. Rebuilds at most four queued
    // chunks every three frames; pending edits retain FIFO order.
    void BeginFrame(const AtlasTexture& atlas);

    // Draw blocks; standalone callers without BeginFrame retain immediate lazy rebuilding.
    void Draw(Shader& shader, const AtlasTexture& atlas,
              const glm::mat4& projection, const glm::mat4& view,
              const glm::mat4& lightSpaceMatrix, TransparentRenderQueue* transparentQueue = nullptr,
              const LightingRenderer* lightingRenderer = nullptr, const LightingFrame* lightingFrame = nullptr);

    void DrawShadowMap(Shader& shader, const AtlasTexture& atlas, const glm::mat4& lightSpaceMatrix);

    // Returns true if a block occupies the given integer grid position.
    bool HasBlockAt(glm::ivec3 pos) const;
    bool OccludesFluidAt(glm::ivec3 pos, const AtlasTexture& atlas) const;

    // Returns the block ID at the given position, or 0 if no block exists there.
    uint32_t GetBlockID(glm::ivec3 pos) const;

    // Returns true if any block exists in the inclusive integer range [minPos, maxPos].
    // Groups lookups by chunk to minimise hash-map overhead at chunk boundaries.
    bool HasAnyBlockInRange(glm::ivec3 minPos, glm::ivec3 maxPos) const;

    // Mark all chunks dirty so they will be rebuilt on the next Draw() call.
    void RebuildVisibility();

    // Immediately rebuild all chunk meshes (blocks must already be placed).
    // Call this on world entry to avoid a large hitch on the first draw frame.
    void RebuildAll(const AtlasTexture& atlas);
    std::uint64_t Revision() const { return revision_; }
    std::uint64_t AnimationShadowRevision() const { return animationShadowRevision_; }
    struct ShadowMeshBounds {
        glm::vec3 min{0.0f}, max{0.0f};
    };
    std::uint64_t ShadowMeshRevision() const { return shadowMeshRevision_; }
    // False requires global invalidation (a world reset, full rebuild, or lost history).
    bool ShadowMeshChangesSince(std::uint64_t revision, std::vector<ShadowMeshBounds>& bounds) const;
    bool SetBlockAnimation(glm::ivec3 pos, const std::string& state);
    bool ClearBlockAnimation(glm::ivec3 pos);
    void UpdateBlockAnimations(float seconds);
    const std::vector<BlockModelVertex>* AnimatedVertices(glm::ivec3 pos) const;
    glm::mat4 AnimationRootTransform(glm::ivec3 pos) const;
    bool ChangesSince(std::uint64_t revision, std::vector<glm::ivec3>& positions) const;

    // Result of a camera ray-cast into the grid.
    struct LookedAtResult {
        bool hit = false;
        glm::ivec3 blockPos{};
        uint32_t blockID = 0;
        const BlockData* blockData = nullptr;
        // Face index: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z
        int faceIndex = -1;
    };

    // Cast a ray from the camera and return info about the first block hit within maxDistance.
    LookedAtResult QueryLookedAt(const Camera& camera, float maxDistance = 8.0f) const;

    // Draw a blue wireframe outline around every block.
    void DrawWireframe(Shader& shader,
                       const glm::mat4& projection, const glm::mat4& view) const;

    // Draw a pink wireframe outline around the block currently looked at.
    void DrawLookedAtBlock(Shader& shader, const Camera& camera,
                           const glm::mat4& projection, const glm::mat4& view) const;

    // Draw a yellow quad outline on the specific face of the looked-at block.
    void DrawLookedAtFace(Shader& shader, const Camera& camera,
                          const glm::mat4& projection, const glm::mat4& view) const;

    int BlockCount() const;

    // Iterate all placed blocks in world space.
    void VisitBlocks(const std::function<void(const glm::ivec3&, uint32_t)>& callback) const;

    // Get the rotation of a placed block (0 if block does not exist).
    uint8_t GetBlockRotation(glm::ivec3 pos) const;

    // Releases process-wide debug mesh GL resources created in Grid.cpp.
    static void ReleaseSharedGLResources();

    // A block at an arbitrary float position (used to render in-flight falling blocks).
    struct FloatBlock {
        glm::vec3 pos;
        uint32_t  blockID;
        uint8_t   layers = 0;
    };

    // Render a list of blocks at continuous float positions using the voxel shader.
    void DrawFloatBlocks(const std::vector<FloatBlock>& blocks,
                         Shader& shader, const AtlasTexture& atlas,
                         const glm::mat4& projection, const glm::mat4& view,
                         const glm::mat4& lightSpaceMatrix);

    // Render a list of float-positioned blocks into the shadow map.
    void DrawFloatBlocksShadow(const std::vector<FloatBlock>& blocks,
                               Shader& shadowShader, const AtlasTexture& atlas,
                               const glm::mat4& lightSpaceMatrix);

    // Returns the set of world positions that hold a gravity-affected block.
    // Maintained incrementally on AddBlock/RemoveBlock/Clear — O(1) per block change.
    const std::unordered_set<glm::ivec3, IVec3Hash>& GravityBlocks() const { return gravityBlocks_; }

    // Mark a resting gravity block as inactive (remove from the active gravity set).
    // Physics calls this when a block is found to have a solid block below it.
    void RestGravityBlock(glm::ivec3 pos) { gravityBlocks_.erase(pos); }

    const std::vector<glm::ivec3>& UpdatingBlocks() const { return updatingBlocks_; }
    // Temperature transforms use their own index rather than scanning decay/growth blocks.
    const std::unordered_set<glm::ivec3, IVec3Hash>& TemperatureBlocks() const { return temperatureBlocks_; }
    uint64_t UpdatingBlocksGeneration() const { return updatingBlocksGeneration_; }
    void RebuildUpdatingBlocks();
    bool CheckDecayDelay(glm::ivec3 pos, uint32_t delay, bool matches);
    bool CheckGrowthInterval(glm::ivec3 pos, double simulationTime, float intervalSeconds,
                             std::optional<float> intervalMaxSeconds = std::nullopt);
    // Includes uninitialized timers so the first eligible check can start the interval.
    bool GrowthCheckDue(glm::ivec3 pos, double simulationTime) const;

private:
    static int      FloorDiv(int a, int b);
    static glm::ivec3 ChunkCoord(glm::ivec3 worldPos);
    static glm::ivec3 LocalPos(glm::ivec3 worldPos, glm::ivec3 chunkCoord);

    template<typename Ft>
    void ForEachBlock(const Ft& callback) const{
        for (const auto& [coord, chunk] : chunks_) {
            const glm::ivec3 origin = coord * Chunk::kSize;
            chunk->ForEachBlock([&](int lx, int ly, int lz, uint32_t blockID, [[maybe_unused]] uint8_t rotation) {
                callback(origin + glm::ivec3(lx, ly, lz), blockID);
            });
        }
    }
    void MarkNeighborChunksDirty(glm::ivec3 worldPos, glm::ivec3 chunkCoord, glm::ivec3 localPos);
    void AddUpdatingBlock(glm::ivec3 pos, uint32_t blockID);
    void RemoveUpdatingBlock(glm::ivec3 pos);
    void RecordChange(glm::ivec3 position, bool all = false);
    void RecordShadowMeshChange(ShadowMeshBounds bounds, bool all = false);
    void MarkAnimationDirty(glm::ivec3 pos);
    void RebuildDirtyMeshes(const AtlasTexture& atlas);
    void QueueDirtyChunk(glm::ivec3 coord);

    struct Change {
        std::uint64_t revision = 0;
        glm::ivec3 position{};
        bool all = false;
    };

    LookedAtResult FindLookedAt(const glm::vec3& rayOrigin, const glm::vec3& rayDirection,
                                 float maxDistance) const;

    const BlockRegistry* registry_ = nullptr;
    std::unordered_map<glm::ivec3, std::unique_ptr<Chunk>, IVec3Hash> chunks_;
    std::unordered_set<glm::ivec3, IVec3Hash> gravityBlocks_;
    std::unordered_set<glm::ivec3, IVec3Hash> temperatureBlocks_;
    std::vector<glm::ivec3> updatingBlocks_;
    std::unordered_map<glm::ivec3, size_t, IVec3Hash> updatingBlockIndices_;
    std::unordered_map<glm::ivec3, uint32_t, IVec3Hash> decayChecks_;
    std::unordered_map<glm::ivec3, double, IVec3Hash> growthDueTimes_;
    uint64_t updatingBlocksGeneration_ = 0;
    std::uint64_t revision_ = 0;
    std::uint64_t animationShadowRevision_ = 0;
    std::unordered_map<glm::ivec3, BlockAnimationPlayer, IVec3Hash> animations_;
    std::vector<Change> changes_;
    struct ShadowMeshChange {
        std::uint64_t revision = 0;
        ShadowMeshBounds bounds{};
        bool all = false;
    };
    std::uint64_t shadowMeshRevision_ = 0;
    std::vector<ShadowMeshChange> shadowMeshChanges_;
    uint64_t meshFrame_ = 0;
    std::deque<glm::ivec3> dirtyChunks_;
    std::unordered_set<glm::ivec3, IVec3Hash> queuedChunks_;
};
