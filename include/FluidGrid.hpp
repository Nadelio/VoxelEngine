#pragma once

#include <cstdint>
#include <functional>
#include <cstdint>
#include <unordered_map>
#include <vector>

#include <glm/glm.hpp>
#include <SDL3/SDL_opengl.h>

#include "AtlasTexture.hpp"
#include "BlockRegistry.hpp"
#include "FluidRegistry.hpp"
#include "Grid.hpp"
#include "Shader.hpp"

class TransparentRenderQueue;

// Stores fluid cells in a 16x16x16 chunked spatial structure.
// Handles Minecraft-style fluid simulation and mesh generation.
class FluidGrid {
public:
    static constexpr int kChunkSize = 16;

    explicit FluidGrid(const FluidRegistry* registry = nullptr) : registry_(registry) {}
    ~FluidGrid();

    FluidGrid(const FluidGrid&) = delete;
    FluidGrid& operator=(const FluidGrid&) = delete;

    void SetRegistry(const FluidRegistry* registry) { registry_ = registry; }
    const FluidRegistry* GetRegistry() const { return registry_; }

    // Place a fluid at world coordinates (marks chunk dirty).
    void SetFluid(int x, int y, int z, uint32_t fluidID, uint8_t level, bool isSource = false);

    // Bulk variant: does not mark dirty, caller must call MarkAllDirty() when done.
    void SetFluidBulk(int x, int y, int z, uint32_t fluidID, uint8_t level, bool isSource = false);

    void RemoveFluid(int x, int y, int z);

    bool     HasFluid   (int x, int y, int z) const;
    uint32_t GetFluidID (int x, int y, int z) const;
    uint8_t  GetFluidLevel(int x, int y, int z) const;
    bool HasFluidInAABB(const glm::vec3& min, const glm::vec3& max) const;

    void VisitFluids(const std::function<void(glm::ivec3, uint32_t, uint8_t, bool)>& callback) const;
    void VisitFluidChunks(const std::function<void(glm::ivec3)>& callback) const;

    void Clear();
    void MarkAllDirty();
    // Synchronize local block occlusion changes, including physics and CLI edits.
    void SyncBlockChanges(const Grid& grid) {
        std::vector<glm::ivec3> changes;
        if (blockGrid_ != &grid || !grid.ChangesSince(blockRevision_, changes))
            MarkAllDirty();
        else
            for (const auto& pos : changes) MarkDirtyAround(pos);
        blockGrid_ = &grid;
        blockRevision_ = grid.Revision();
    }
    // Call once per render frame to coalesce mesh rebuilds over three frames.
    void BeginFrame() { ++meshFrame_; }

    // Eagerly rebuild all chunk meshes (call after bulk placement).
    void RebuildAll(const AtlasTexture& atlas,
                    const std::function<bool(glm::ivec3)>& hasBlockAt);

    int FluidCount() const;

    // Run one snapshot-based simulation step (at most one cell of propagation).
    //   hasBlockAt  - returns true if a solid block occupies that world position
    //   getBlockID  - returns the block ID; hasBlockAt distinguishes air from block ID 0
    //   setBlock    - called by interaction rules to place a block (replaces fluid)
    // With parallel=true, hasBlockAt must support concurrent read-only calls.
    void Tick(const std::function<bool(glm::ivec3)>&          hasBlockAt,
              const std::function<uint32_t(glm::ivec3)>&      getBlockID,
              const std::function<void(glm::ivec3, uint32_t)>& setBlock,
              const BlockRegistry& blocks,
              const std::function<float(glm::ivec3)>& temperatureAt = {},
              double temperatureTickSeconds = 0.25,
              bool parallel = false);

    // Render all fluid chunks, or append their faces to a shared transparent pass.
    void Draw(Shader& shader, const AtlasTexture& atlas,
              const glm::mat4& projection, const glm::mat4& view,
              const glm::mat4& lightSpaceMatrix,
              const std::function<bool(glm::ivec3)>& hasBlockAt,
              TransparentRenderQueue* transparentQueue = nullptr);

    // --- Internal accessors used by mesh generation helpers ---
    uint8_t  GetLevelAtWorld(int x, int y, int z) const;
    uint32_t GetIDAtWorld   (int x, int y, int z) const;

private:
    struct FluidCell {
        bool     exists   = false;
        uint32_t fluidID  = 0;
        uint8_t  level    = 0;      // 0=empty, 1..sourceLevel-1=flowing, sourceLevel=source
        bool     isSource = false;  // permanent source – never removed by simulation
    };

    struct FluidChunk {
        FluidCell cells[kChunkSize][kChunkSize][kChunkSize]{};
        int  cellCount  = 0;
        bool dirty      = true;
        GLuint vao      = 0;
        GLuint vbo      = 0;
        GLuint ebo      = 0;
        int  indexCount = 0;
        struct Face {
            glm::vec3 center;
            glm::vec3 normal;
        };
        std::vector<Face> faces;
    };

    struct IVec3Hash {
        size_t operator()(const glm::ivec3& v) const noexcept {
            size_t h = static_cast<size_t>(v.x) * 2654435761u;
            h ^= static_cast<size_t>(v.y) * 805459861u;
            h ^= static_cast<size_t>(v.z) * 3674653429u;
            return h;
        }
    };

    glm::ivec3  WorldToChunk(glm::ivec3 pos) const;
    glm::ivec3  WorldToLocal(glm::ivec3 pos) const;

    FluidChunk& GetOrCreateChunk(glm::ivec3 chunkPos);
    FluidChunk* GetChunk        (glm::ivec3 chunkPos);
    const FluidChunk* GetChunk  (glm::ivec3 chunkPos) const;

    void MarkDirtyAround(glm::ivec3 pos);
    bool RebuildChunkMesh(glm::ivec3 chunkPos, FluidChunk& chunk, const AtlasTexture& atlas,
                          const std::function<bool(glm::ivec3)>& hasBlockAt);
    bool EnsureChunkGPU  (FluidChunk& chunk);
    static bool LoadGLFunctions();

    std::unordered_map<glm::ivec3, FluidChunk, IVec3Hash> chunks_;
    std::unordered_map<glm::ivec3, double, IVec3Hash> freezeCredits_;
    const FluidRegistry* registry_ = nullptr;
    const Grid* blockGrid_ = nullptr;
    uint64_t blockRevision_ = 0;
    uint64_t meshFrame_ = 0;
};
