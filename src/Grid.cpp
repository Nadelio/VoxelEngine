#include "Grid.hpp"
#include "TransparentRenderQueue.hpp"
#include "LightingRenderer.hpp"
#include "Frustum.hpp"

#include <array>
#include <algorithm>
#include <cmath>
#include <functional>
#include <random>
#include "MeshConstants.hpp"

#include <SDL3/SDL.h>

#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

namespace {
    PFNGLGENVERTEXARRAYSPROC pglGenVertexArrays = nullptr;
    PFNGLBINDVERTEXARRAYPROC pglBindVertexArray = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC pglDeleteVertexArrays = nullptr;
    PFNGLGENBUFFERSPROC pglGenBuffers = nullptr;
    PFNGLBINDBUFFERPROC pglBindBuffer = nullptr;
    PFNGLDELETEBUFFERSPROC pglDeleteBuffers = nullptr;
    PFNGLBUFFERDATAPROC pglBufferData = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC pglVertexAttribPointer = nullptr;
    PFNGLENABLEVERTEXATTRIBARRAYPROC pglEnableVertexAttribArray = nullptr;

    bool gWireframeGlLoaded = false;
    GLuint gWireframeVao = 0;
    GLuint gWireframeVbo = 0;
    GLuint gFaceVao = 0;
    GLuint gFaceVbo = 0;
    GLuint gFallVao = 0;
    GLuint gFallVbo = 0;
    GLuint gFallEbo = 0;

    SDL_FunctionPointer GLProc(const char* name) {
        return SDL_GL_GetProcAddress(name);
    }

    bool LoadWireframeGLFunctions() {
        if (gWireframeGlLoaded) {
            return true;
        }

        pglGenVertexArrays = reinterpret_cast<PFNGLGENVERTEXARRAYSPROC>(GLProc("glGenVertexArrays"));
        pglBindVertexArray = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>(GLProc("glBindVertexArray"));
        pglDeleteVertexArrays = reinterpret_cast<PFNGLDELETEVERTEXARRAYSPROC>(GLProc("glDeleteVertexArrays"));
        pglGenBuffers = reinterpret_cast<PFNGLGENBUFFERSPROC>(GLProc("glGenBuffers"));
        pglBindBuffer = reinterpret_cast<PFNGLBINDBUFFERPROC>(GLProc("glBindBuffer"));
        pglDeleteBuffers = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(GLProc("glDeleteBuffers"));
        pglBufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(GLProc("glBufferData"));
        pglVertexAttribPointer = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(GLProc("glVertexAttribPointer"));
        pglEnableVertexAttribArray = reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(GLProc("glEnableVertexAttribArray"));

        gWireframeGlLoaded = pglGenVertexArrays && pglBindVertexArray && pglDeleteVertexArrays &&
            pglGenBuffers && pglBindBuffer && pglDeleteBuffers && pglBufferData &&
            pglVertexAttribPointer && pglEnableVertexAttribArray;
        return gWireframeGlLoaded;
    }

    bool InitializeWireframeMesh() {
        if (gWireframeVao != 0 && gWireframeVbo != 0) {
            return true;
        }
        if (!LoadWireframeGLFunctions()) {
            return false;
        }

        constexpr std::array<float, 72> kWireframeVertices = {
            -0.5f, -0.5f, -0.5f,  0.5f, -0.5f, -0.5f,
            0.5f, -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,
            0.5f,  0.5f, -0.5f, -0.5f,  0.5f, -0.5f,
            -0.5f,  0.5f, -0.5f, -0.5f, -0.5f, -0.5f,
            -0.5f, -0.5f,  0.5f,  0.5f, -0.5f,  0.5f,
            0.5f, -0.5f,  0.5f,  0.5f,  0.5f,  0.5f,
            0.5f,  0.5f,  0.5f, -0.5f,  0.5f,  0.5f,
            -0.5f,  0.5f,  0.5f, -0.5f, -0.5f,  0.5f,
            -0.5f, -0.5f, -0.5f, -0.5f, -0.5f,  0.5f,
            0.5f, -0.5f, -0.5f,  0.5f, -0.5f,  0.5f,
            0.5f,  0.5f, -0.5f,  0.5f,  0.5f,  0.5f,
            -0.5f,  0.5f, -0.5f, -0.5f,  0.5f,  0.5f,
        };

        pglGenVertexArrays(1, &gWireframeVao);
        pglGenBuffers(1, &gWireframeVbo);

        pglBindVertexArray(gWireframeVao);
        pglBindBuffer(GL_ARRAY_BUFFER, gWireframeVbo);
        pglBufferData(GL_ARRAY_BUFFER, sizeof(kWireframeVertices), kWireframeVertices.data(), GL_STATIC_DRAW);
        pglVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
        pglEnableVertexAttribArray(0);
        pglBindBuffer(GL_ARRAY_BUFFER, 0);
        pglBindVertexArray(0);
        return true;
    }

    bool InitializeFaceMesh() {
        if (gFaceVao != 0 && gFaceVbo != 0) {
            return true;
        }
        if (!LoadWireframeGLFunctions()) {
            return false;
        }

        constexpr std::array<float, 72> kFaceQuadVertices = {
            // +X
            0.502f, -0.5f, -0.5f,   0.502f, -0.5f,  0.5f,   0.502f,  0.5f,  0.5f,   0.502f,  0.5f, -0.5f,
            // -X
            -0.502f, -0.5f,  0.5f,  -0.502f, -0.5f, -0.5f,  -0.502f,  0.5f, -0.5f,  -0.502f,  0.5f,  0.5f,
            // +Y
            -0.5f,  0.502f, -0.5f,   0.5f,  0.502f, -0.5f,   0.5f,  0.502f,  0.5f,  -0.5f,  0.502f,  0.5f,
            // -Y
            -0.5f, -0.502f,  0.5f,   0.5f, -0.502f,  0.5f,   0.5f, -0.502f, -0.5f,  -0.5f, -0.502f, -0.5f,
            // +Z
            -0.5f, -0.5f,  0.502f,   0.5f, -0.5f,  0.502f,   0.5f,  0.5f,  0.502f,  -0.5f,  0.5f,  0.502f,
            // -Z
            0.5f, -0.5f, -0.502f,  -0.5f, -0.5f, -0.502f,  -0.5f,  0.5f, -0.502f,   0.5f,  0.5f, -0.502f,
        };

        pglGenVertexArrays(1, &gFaceVao);
        pglGenBuffers(1, &gFaceVbo);
        pglBindVertexArray(gFaceVao);
        pglBindBuffer(GL_ARRAY_BUFFER, gFaceVbo);
        pglBufferData(GL_ARRAY_BUFFER, sizeof(kFaceQuadVertices), kFaceQuadVertices.data(), GL_STATIC_DRAW);
        pglVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, sizeof(float) * 3, nullptr);
        pglEnableVertexAttribArray(0);
        pglBindBuffer(GL_ARRAY_BUFFER, 0);
        pglBindVertexArray(0);
        return true;
    }

    bool InitFallMesh() {
        if (gFallVao != 0) return true;
        if (!LoadWireframeGLFunctions()) return false;

        constexpr std::array<uint32_t, 36> kIdx = {
             0,  1,  2,   2,  3,  0,
             4,  5,  6,   6,  7,  4,
             8,  9, 10,  10, 11,  8,
            12, 13, 14,  14, 15, 12,
            16, 17, 18,  18, 19, 16,
            20, 21, 22,  22, 23, 20,
        };

        pglGenVertexArrays(1, &gFallVao);
        pglGenBuffers(1, &gFallVbo);
        pglGenBuffers(1, &gFallEbo);

        pglBindVertexArray(gFallVao);
        pglBindBuffer(GL_ARRAY_BUFFER, gFallVbo);
        pglBufferData(GL_ARRAY_BUFFER, 24 * 10 * static_cast<GLsizeiptr>(sizeof(float)),
                      nullptr, GL_DYNAMIC_DRAW);
        pglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, gFallEbo);
        pglBufferData(GL_ELEMENT_ARRAY_BUFFER,
                      static_cast<GLsizeiptr>(sizeof(kIdx)), kIdx.data(), GL_STATIC_DRAW);
        
        pglVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 10 * static_cast<GLsizei>(sizeof(float)),
                               reinterpret_cast<void*>(0));
        pglEnableVertexAttribArray(0);
        pglVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, 10 * static_cast<GLsizei>(sizeof(float)),
                               reinterpret_cast<void*>(3 * sizeof(float)));
        pglEnableVertexAttribArray(1);
        pglVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE, 10 * static_cast<GLsizei>(sizeof(float)),
                               reinterpret_cast<void*>(5 * sizeof(float)));
        pglEnableVertexAttribArray(2);
        pglVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE, 10 * static_cast<GLsizei>(sizeof(float)),
                       reinterpret_cast<void*>(7 * sizeof(float)));
        pglEnableVertexAttribArray(3);
        pglBindVertexArray(0);
        return true;
    }

    [[maybe_unused]] bool IntersectRayAabb(const glm::vec3& rayOrigin, const glm::vec3& rayDirection,
                        const glm::vec3& aabbMin, const glm::vec3& aabbMax,
                        float maxDistance, float& outDistance) {
        float tMin = 0.0f;
        float tMax = maxDistance;

        for (int axis = 0; axis < 3; ++axis) {
            const float origin = rayOrigin[axis];
            const float direction = rayDirection[axis];
            const float slabMin = aabbMin[axis];
            const float slabMax = aabbMax[axis];

            if (glm::abs(direction) < 0.0001f) {
                if (origin < slabMin || origin > slabMax) {
                    return false;
                }
                continue;
            }

            const float inverseDirection = 1.0f / direction;
            float t0 = (slabMin - origin) * inverseDirection;
            float t1 = (slabMax - origin) * inverseDirection;
            if (t0 > t1) {
                const float swapValue = t0;
                t0 = t1;
                t1 = swapValue;
            }

            if (t0 > tMin) {
                tMin = t0;
            }
            if (t1 < tMax) {
                tMax = t1;
            }
            if (tMin > tMax) {
                return false;
            }
        }

        outDistance = tMin;
        return true;
    }

}

size_t Grid::IVec3Hash::operator()(const glm::ivec3& v) const noexcept {
    size_t h = 0;
    h ^= std::hash<int>{}(v.x) + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= std::hash<int>{}(v.y) + 0x9e3779b9u + (h << 6) + (h >> 2);
    h ^= std::hash<int>{}(v.z) + 0x9e3779b9u + (h << 6) + (h >> 2);
    return h;
}

void Grid::AddUpdatingBlock(glm::ivec3 pos, uint32_t blockID) {
    const BlockData* block = registry_ ? registry_->Get(blockID) : nullptr;
    if (!block || (!block->decay.enabled && !block->growth.enabled &&
                    !block->temperatureTransform.enabled)) return;
    if (block->temperatureTransform.enabled) temperatureBlocks_.insert(pos);
    if (!block->decay.enabled && !block->temperatureTransform.enabled &&
        block->layers.enabled && block->growth.replacementName.empty() &&
        block->growth.structureName.empty() &&
        !block->growth.replacementID && GetBlockLayers(pos) >= block->layers.maxLayers)
        return;
    const auto result = updatingBlockIndices_.emplace(pos, updatingBlocks_.size());
    if (result.second) updatingBlocks_.push_back(pos);
}

void Grid::RemoveUpdatingBlock(glm::ivec3 pos) {
    decayChecks_.erase(pos);
    growthDueTimes_.erase(pos);
    temperatureBlocks_.erase(pos);
    const auto it = updatingBlockIndices_.find(pos);
    if (it == updatingBlockIndices_.end()) return;
    const size_t index = it->second;
    const glm::ivec3 last = updatingBlocks_.back();
    updatingBlocks_[index] = last;
    updatingBlockIndices_.find(last)->second = index;
    updatingBlocks_.pop_back();
    updatingBlockIndices_.erase(it);
}

bool Grid::CheckDecayDelay(glm::ivec3 pos, uint32_t delay, bool matches) {
    if (delay == 0) return matches;
    if (!matches) {
        decayChecks_.erase(pos);
        return false;
    }
    uint32_t& checks = decayChecks_[pos];
    if (checks >= delay) return true;
    ++checks;
    return false;
}

bool Grid::CheckGrowthInterval(glm::ivec3 pos, double simulationTime, float intervalSeconds,
                               std::optional<float> intervalMaxSeconds) {
    if (!std::isfinite(simulationTime) || !std::isfinite(intervalSeconds) ||
        intervalSeconds <= 0.0f ||
        (intervalMaxSeconds && (!std::isfinite(*intervalMaxSeconds) ||
                                *intervalMaxSeconds < intervalSeconds)) ||
        !std::isfinite(simulationTime + intervalMaxSeconds.value_or(intervalSeconds))) return false;
    auto it = growthDueTimes_.find(pos);
    if (it != growthDueTimes_.end() && simulationTime < it->second) return false;
    float delay = intervalSeconds;
    if (intervalMaxSeconds && *intervalMaxSeconds > intervalSeconds) {
        static thread_local std::mt19937 engine(std::random_device{}());
        delay = std::uniform_real_distribution<float>(intervalSeconds, *intervalMaxSeconds)(engine);
    }
    const bool due = it != growthDueTimes_.end();
    growthDueTimes_[pos] = simulationTime + delay;
    return due;
}

bool Grid::GrowthCheckDue(glm::ivec3 pos, double simulationTime) const {
    const auto it = growthDueTimes_.find(pos);
    return it == growthDueTimes_.end() || simulationTime >= it->second;
}

void Grid::RebuildUpdatingBlocks() {
    ++updatingBlocksGeneration_;
    updatingBlocks_.clear();
    updatingBlockIndices_.clear();
    temperatureBlocks_.clear();
    decayChecks_.clear();
    growthDueTimes_.clear();
    ForEachBlock([this](glm::ivec3 pos, uint32_t blockID) {
        AddUpdatingBlock(pos, blockID);
    });
}

void Grid::SetRegistry(const BlockRegistry* registry) {
    if (!animations_.empty()) {
        animations_.clear();
        ++animationShadowRevision_;
        for (auto& [coord, chunk] : chunks_) QueueDirtyChunk(coord);
    }
    registry_ = registry;
    ++revision_;
    RecordChange({}, true);
    RebuildUpdatingBlocks();
}

void Grid::MarkAnimationDirty(glm::ivec3 pos) {
    QueueDirtyChunk(ChunkCoord(pos));
    ++animationShadowRevision_;
}

const std::vector<BlockModelVertex>* Grid::AnimatedVertices(glm::ivec3 pos) const {
    const auto it = animations_.find(pos);
    return it == animations_.end() ? nullptr : &it->second.Vertices();
}

glm::mat4 Grid::AnimationRootTransform(glm::ivec3 pos) const {
    const auto it = animations_.find(pos);
    if (it == animations_.end()) return glm::mat4(1.0f);
    const BlockData* block = registry_ ? registry_->Get(GetBlockID(pos)) : nullptr;
    if (!block) throw std::runtime_error("Animated block is no longer registered.");
    return it->second.NodeDelta(block->modelConfig.rootNode);
}

bool Grid::SetBlockAnimation(glm::ivec3 pos, const std::string& state) {
    if (!registry_ || !HasBlockAt(pos)) return false;
    const BlockData* block = registry_->Get(GetBlockID(pos));
    if (!block || !block->animatedModel || !block->modelConfig.animation.states.count(state)) return false;
    auto [it, inserted] = animations_.try_emplace(pos);
    if (inserted) it->second.Reset(block->animatedModel, block->modelConfig.animation, false);
    if (it->second.IsPlayingState(state)) return true;
    if (!it->second.SetState(state)) return false;
    MarkAnimationDirty(pos);
    return true;
}

bool Grid::ClearBlockAnimation(glm::ivec3 pos) {
    if (!animations_.erase(pos)) return false;
    MarkAnimationDirty(pos);
    return true;
}

void Grid::UpdateBlockAnimations(float seconds) {
    if (!std::isfinite(seconds) || seconds < 0.0f)
        throw std::invalid_argument("Invalid block animation elapsed time.");
    for (auto& [pos, player] : animations_)
        if (player.Advance(seconds)) MarkAnimationDirty(pos);
}

void Grid::RecordChange(glm::ivec3 position, bool all) {
    if (changes_.empty()) changes_.resize(4096);
    changes_[revision_ % changes_.size()] = {revision_, position, all};
}

bool Grid::ChangesSince(std::uint64_t revision, std::vector<glm::ivec3>& positions) const {
    if (revision == revision_) return true;
    if (changes_.empty() || revision > revision_ || revision_ - revision > changes_.size()) return false;
    for (std::uint64_t current = revision + 1; current <= revision_; ++current) {
        const Change& change = changes_[current % changes_.size()];
        if (change.revision != current || change.all) return false;
        positions.push_back(change.position);
    }
    return true;
}

void Grid::RecordShadowMeshChange(ShadowMeshBounds bounds, bool all) {
    if (shadowMeshChanges_.empty()) shadowMeshChanges_.resize(4096);
    ++shadowMeshRevision_;
    shadowMeshChanges_[shadowMeshRevision_ % shadowMeshChanges_.size()] = {shadowMeshRevision_, bounds, all};
}

bool Grid::ShadowMeshChangesSince(std::uint64_t revision, std::vector<ShadowMeshBounds>& bounds) const {
    if (revision == shadowMeshRevision_) return true;
    if (shadowMeshChanges_.empty() || revision > shadowMeshRevision_ ||
        shadowMeshRevision_ - revision > shadowMeshChanges_.size()) return false;
    for (std::uint64_t current = revision + 1; current <= shadowMeshRevision_; ++current) {
        const ShadowMeshChange& change = shadowMeshChanges_[current % shadowMeshChanges_.size()];
        if (change.revision != current || change.all) return false;
        bounds.push_back(change.bounds);
    }
    return true;
}

int Grid::FloorDiv(int a, int b) {
    return a / b - (a % b != 0 && (a ^ b) < 0);
}

glm::ivec3 Grid::ChunkCoord(glm::ivec3 worldPos) {
    return glm::ivec3(FloorDiv(worldPos.x, Chunk::kSize),
                      FloorDiv(worldPos.y, Chunk::kSize),
                      FloorDiv(worldPos.z, Chunk::kSize));
}

glm::ivec3 Grid::LocalPos(glm::ivec3 worldPos, glm::ivec3 chunkCoord) {
    return worldPos - chunkCoord * Chunk::kSize;
}

bool Grid::HasAnyBlockInRange(glm::ivec3 minPos, glm::ivec3 maxPos) const {
    const glm::ivec3 minChunk = ChunkCoord(minPos);
    const glm::ivec3 maxChunk = ChunkCoord(maxPos);
    for (int cx = minChunk.x; cx <= maxChunk.x; ++cx) {
        for (int cy = minChunk.y; cy <= maxChunk.y; ++cy) {
            for (int cz = minChunk.z; cz <= maxChunk.z; ++cz) {
                const glm::ivec3 cc{cx, cy, cz};
                auto it = chunks_.find(cc);
                if (it == chunks_.end()) continue;
                const glm::ivec3 origin = cc * Chunk::kSize;
                const int lxMin = std::max(minPos.x - origin.x, 0);
                const int lyMin = std::max(minPos.y - origin.y, 0);
                const int lzMin = std::max(minPos.z - origin.z, 0);
                const int lxMax = std::min(maxPos.x - origin.x, Chunk::kSize - 1);
                const int lyMax = std::min(maxPos.y - origin.y, Chunk::kSize - 1);
                const int lzMax = std::min(maxPos.z - origin.z, Chunk::kSize - 1);
                for (int lx = lxMin; lx <= lxMax; ++lx)
                    for (int ly = lyMin; ly <= lyMax; ++ly)
                        for (int lz = lzMin; lz <= lzMax; ++lz)
                            if (it->second->HasBlock(lx, ly, lz))
                                return true;
            }
        }
    }
    return false;
}

void Grid::MarkNeighborChunksDirty(glm::ivec3 /*worldPos*/, glm::ivec3 chunkCoord, glm::ivec3 localPos) {
    const int dirs[3][2] = {{-1, 0}, {-1, 1}, {-1, 2}};

    auto tryMarkDirty = [&](glm::ivec3 neighborCoord) {
        QueueDirtyChunk(neighborCoord);
    };

    if (localPos.x == 0)              tryMarkDirty(chunkCoord + glm::ivec3(-1, 0, 0));
    if (localPos.x == Chunk::kSize-1) tryMarkDirty(chunkCoord + glm::ivec3( 1, 0, 0));
    if (localPos.y == 0)              tryMarkDirty(chunkCoord + glm::ivec3( 0,-1, 0));
    if (localPos.y == Chunk::kSize-1) tryMarkDirty(chunkCoord + glm::ivec3( 0, 1, 0));
    if (localPos.z == 0)              tryMarkDirty(chunkCoord + glm::ivec3( 0, 0,-1));
    if (localPos.z == Chunk::kSize-1) tryMarkDirty(chunkCoord + glm::ivec3( 0, 0, 1));

    (void)dirs;  
}

bool Grid::AddBlock(int x, int y, int z, uint32_t blockID, uint8_t rotation, uint8_t layers) {
    if (registry_ && !registry_->Get(blockID)) {
        return false;
    }

    const glm::ivec3 worldPos(x, y, z);
    if (HasBlockAt(worldPos)) return false;

    const glm::ivec3 cc = ChunkCoord(worldPos);
    const glm::ivec3 lp = LocalPos(worldPos, cc);

    auto it = chunks_.find(cc);
    if (it == chunks_.end()) {
        it = chunks_.emplace(cc, std::make_unique<Chunk>()).first;
    }
    if (layers == 0 && registry_) {
        if (const BlockData* bd = registry_->Get(blockID); bd && bd->layers.enabled)
            layers = bd->layers.defaultLayers;
    }
    it->second->SetBlock(lp.x, lp.y, lp.z, blockID, rotation, layers);
    ++revision_;
    RecordChange(worldPos);
    AddUpdatingBlock(worldPos, blockID);
    QueueDirtyChunk(cc);
    MarkNeighborChunksDirty(worldPos, cc, lp);
    if (registry_) {
        const BlockData* bd = registry_->Get(blockID);
        if (bd && bd->affectedByGravity)
            gravityBlocks_.insert(worldPos);
    }
    return true;
}

void Grid::AddBlockBulk(int x, int y, int z, uint32_t blockID, uint8_t rotation, uint8_t layers) {
    const glm::ivec3 worldPos(x, y, z);
    const glm::ivec3 cc = ChunkCoord(worldPos);
    const glm::ivec3 lp = LocalPos(worldPos, cc);

    auto it = chunks_.find(cc);
    if (it == chunks_.end()) {
        it = chunks_.emplace(cc, std::make_unique<Chunk>()).first;
    }
    if (it->second->HasBlock(lp.x, lp.y, lp.z)) {
        animations_.erase(worldPos);
        RemoveUpdatingBlock(worldPos);
        gravityBlocks_.erase(worldPos);
        growthDueTimes_.erase(worldPos);
    }
    if (layers == 0 && registry_) {
        if (const BlockData* bd = registry_->Get(blockID); bd && bd->layers.enabled)
            layers = bd->layers.defaultLayers;
    }
    it->second->SetBlock(lp.x, lp.y, lp.z, blockID, rotation, layers);
    QueueDirtyChunk(cc);
    ++revision_;
    RecordChange(worldPos);
    AddUpdatingBlock(worldPos, blockID);
    if (registry_) {
        const BlockData* bd = registry_->Get(blockID);
        if (bd && bd->affectedByGravity)
            gravityBlocks_.insert(worldPos);
    }
}

bool Grid::RemoveBlock(glm::ivec3 pos) {
    const glm::ivec3 cc = ChunkCoord(pos);
    auto it = chunks_.find(cc);
    if (it == chunks_.end()) return false;

    const glm::ivec3 lp = LocalPos(pos, cc);
    if (!it->second->RemoveBlock(lp.x, lp.y, lp.z)) return false;
    animations_.erase(pos);
    ++revision_;
    RecordChange(pos);

    QueueDirtyChunk(cc);
    MarkNeighborChunksDirty(pos, cc, lp);
    gravityBlocks_.erase(pos);
    RemoveUpdatingBlock(pos);
    growthDueTimes_.erase(pos);

    // Re-activate any gravity block that was resting on this one.
    if (registry_) {
        const glm::ivec3 above = pos + glm::ivec3(0, 1, 0);
        const uint32_t aboveID = GetBlockID(above);
        if (aboveID != 0) {
            const BlockData* bd = registry_->Get(aboveID);
            if (bd && bd->affectedByGravity)
                gravityBlocks_.insert(above);
        }
    }

    if (it->second->IsEmpty()) {
        if (it->second->IndexCount() > 0) {
            const glm::vec3 origin(cc * Chunk::kSize);
            RecordShadowMeshChange({origin + it->second->MeshMin(), origin + it->second->MeshMax()});
        }
        chunks_.erase(it);
    }
    return true;
}

void Grid::Clear() {
    RecordShadowMeshChange({}, true);
    ++revision_;
    RecordChange({}, true);
    ++updatingBlocksGeneration_;
    chunks_.clear();
    dirtyChunks_.clear();
    queuedChunks_.clear();
    animations_.clear();
    gravityBlocks_.clear();
    temperatureBlocks_.clear();
    updatingBlocks_.clear();
    updatingBlockIndices_.clear();
    decayChecks_.clear();
    growthDueTimes_.clear();
}

bool Grid::HasBlockAt(glm::ivec3 pos) const {
    const glm::ivec3 cc = ChunkCoord(pos);
    auto it = chunks_.find(cc);
    if (it == chunks_.end()) return false;
    const glm::ivec3 lp = LocalPos(pos, cc);
    return it->second->HasBlock(lp.x, lp.y, lp.z);
}

bool Grid::OccludesFluidAt(glm::ivec3 pos, const AtlasTexture& atlas) const {
    const glm::ivec3 cc = ChunkCoord(pos);
    auto it = chunks_.find(cc);
    if (it == chunks_.end()) return false;
    const glm::ivec3 lp = LocalPos(pos, cc);
    const Chunk& chunk = *it->second;
    if (!chunk.HasBlock(lp.x, lp.y, lp.z)) return false;
    const BlockData* block = registry_ ? registry_->Get(chunk.GetBlockID(lp.x, lp.y, lp.z)) : nullptr;
    if (!block) return true;
    if (block->IsSeeThrough(atlas)) return false;
    if (!block->layers.enabled) return true;
    const uint8_t layers = chunk.GetBlockLayers(lp.x, lp.y, lp.z);
    return block->layers.Height(layers) >= 1.0f;
}

uint32_t Grid::GetBlockID(glm::ivec3 pos) const {
    const glm::ivec3 cc = ChunkCoord(pos);
    auto it = chunks_.find(cc);
    if (it == chunks_.end()) return 0;
    const glm::ivec3 lp = LocalPos(pos, cc);
    if (!it->second->HasBlock(lp.x, lp.y, lp.z)) return 0;
    return it->second->GetBlockID(lp.x, lp.y, lp.z);
}

void Grid::RebuildVisibility() {
    ++revision_;
    RecordChange({}, true);
    for (auto& [coord, chunk] : chunks_) {
        QueueDirtyChunk(coord);
    }
}

void Grid::RebuildAll(const AtlasTexture& atlas) {
    if (!registry_) return;
    ++revision_;
    RecordChange({}, true);
    for (auto& [coord, chunk] : chunks_) {
        const glm::ivec3 origin = coord * Chunk::kSize;
        chunk->MarkDirty();
        if (!chunk->RebuildMesh(origin, atlas, *registry_,
            [this](glm::ivec3 p) -> std::optional<Chunk::Neighbor> {
                if (!HasBlockAt(p)) return std::nullopt;
                return Chunk::Neighbor{GetBlockID(p), GetBlockLayers(p)};
            }, [this](glm::ivec3 p) { return AnimatedVertices(p); }))
            throw std::runtime_error("Failed to rebuild a block chunk mesh.");
    }
    dirtyChunks_.clear();
    queuedChunks_.clear();
    RecordShadowMeshChange({}, true);
}

void Grid::BeginFrame(const AtlasTexture& atlas) {
    if (meshFrame_++ % 3 == 0) RebuildDirtyMeshes(atlas);
}

void Grid::RebuildDirtyMeshes(const AtlasTexture& atlas) {
    if (!registry_) return;
    bool rebuilt = false;
    const size_t count = meshFrame_ == 0 ? dirtyChunks_.size() : std::min<size_t>(4, dirtyChunks_.size());
    for (size_t i = 0; i < count; ++i) {
        const glm::ivec3 coord = dirtyChunks_.front();
        dirtyChunks_.pop_front();
        queuedChunks_.erase(coord);
        const auto it = chunks_.find(coord);
        if (it == chunks_.end()) continue;
        Chunk* chunk = it->second.get();
        if (!chunk->IsDirty()) continue;
        const glm::vec3 origin(coord * Chunk::kSize);
        ShadowMeshBounds bounds{origin - glm::vec3(0.5f), origin + glm::vec3(Chunk::kSize - 0.5f)};
        if (chunk->IndexCount() > 0) {
            bounds.min = glm::min(bounds.min, origin + chunk->MeshMin());
            bounds.max = glm::max(bounds.max, origin + chunk->MeshMax());
        }
        if (!chunk->RebuildMesh(coord * Chunk::kSize, atlas, *registry_,
            [this](glm::ivec3 p) -> std::optional<Chunk::Neighbor> {
                if (!HasBlockAt(p)) return std::nullopt;
                return Chunk::Neighbor{GetBlockID(p), GetBlockLayers(p)};
            }, [this](glm::ivec3 p) { return AnimatedVertices(p); }))
            throw std::runtime_error("Failed to rebuild a block chunk mesh.");
        if (chunk->IndexCount() > 0) {
            bounds.min = glm::min(bounds.min, origin + chunk->MeshMin());
            bounds.max = glm::max(bounds.max, origin + chunk->MeshMax());
        }
        RecordShadowMeshChange(bounds);
        rebuilt = true;
    }
    // Deferred geometry must invalidate cached shadows when it actually reaches the GPU.
    if (rebuilt) ++animationShadowRevision_;
}

void Grid::QueueDirtyChunk(glm::ivec3 coord) {
    const auto it = chunks_.find(coord);
    if (it == chunks_.end()) return;
    it->second->MarkDirty();
    if (queuedChunks_.insert(coord).second) dirtyChunks_.push_back(coord);
}

int Grid::BlockCount() const {
    int total = 0;
    for (const auto& [coord, chunk] : chunks_) {
        total += chunk->BlockCount();
    }
    return total;
}

void Grid::VisitBlocks(const std::function<void(const glm::ivec3&, uint32_t)>& callback) const {
    ForEachBlock(callback);
}

uint8_t Grid::GetBlockRotation(glm::ivec3 pos) const {
    const glm::ivec3 cc = ChunkCoord(pos);
    const auto it = chunks_.find(cc);
    if (it == chunks_.end()) return 0;
    const glm::ivec3 lp = LocalPos(pos, cc);
    if (!it->second->HasBlock(lp.x, lp.y, lp.z)) return 0;
    return it->second->GetBlockRotation(lp.x, lp.y, lp.z);
}

uint8_t Grid::GetBlockLayers(glm::ivec3 pos) const {
    const glm::ivec3 cc = ChunkCoord(pos);
    const auto it = chunks_.find(cc);
    if (it == chunks_.end()) return 0;
    const glm::ivec3 lp = LocalPos(pos, cc);
    if (!it->second->HasBlock(lp.x, lp.y, lp.z)) return 0;
    return it->second->GetBlockLayers(lp.x, lp.y, lp.z);
}

bool Grid::SetBlockLayers(glm::ivec3 pos, uint8_t layers) {
    const glm::ivec3 cc = ChunkCoord(pos);
    const auto it = chunks_.find(cc);
    if (it == chunks_.end()) return false;
    const glm::ivec3 lp = LocalPos(pos, cc);
    if (!it->second->HasBlock(lp.x, lp.y, lp.z)) return false;
    const BlockData* block = registry_ ? registry_->Get(it->second->GetBlockID(lp.x, lp.y, lp.z)) : nullptr;
    if (!block || !block->layers.enabled ||
        layers < block->layers.minLayers || layers > block->layers.maxLayers) return false;
    if (!it->second->SetBlockLayers(lp.x, lp.y, lp.z, layers)) return false;
    QueueDirtyChunk(cc);
    if (layers == block->layers.maxLayers && !block->decay.enabled &&
        !block->temperatureTransform.enabled && block->growth.replacementName.empty() &&
        block->growth.structureName.empty() &&
        !block->growth.replacementID)
        RemoveUpdatingBlock(pos);
    else
        AddUpdatingBlock(pos, block->blockID);
    ++revision_;
    RecordChange(pos);
    MarkNeighborChunksDirty(pos, cc, lp);
    return true;
}

bool Grid::IncrementBlockLayers(glm::ivec3 pos, uint32_t blockID) {
    if (!registry_ || !HasBlockAt(pos) || GetBlockID(pos) != blockID) return false;
    const BlockData* bd = registry_->Get(blockID);
    if (!bd || !bd->layers.enabled) return false;
    const uint8_t current = std::clamp(
        GetBlockLayers(pos), bd->layers.minLayers, bd->layers.maxLayers);
    if (current >= bd->layers.maxLayers) return false;
    return SetBlockLayers(pos, static_cast<uint8_t>(current + 1));
}

void Grid::ReleaseSharedGLResources() {
    if (!LoadWireframeGLFunctions()) {
        return;
    }

    if (gWireframeVbo != 0) {
        pglDeleteBuffers(1, &gWireframeVbo);
        gWireframeVbo = 0;
    }
    if (gWireframeVao != 0) {
        pglDeleteVertexArrays(1, &gWireframeVao);
        gWireframeVao = 0;
    }

    if (gFaceVbo != 0) {
        pglDeleteBuffers(1, &gFaceVbo);
        gFaceVbo = 0;
    }
    if (gFaceVao != 0) {
        pglDeleteVertexArrays(1, &gFaceVao);
        gFaceVao = 0;
    }

    if (gFallEbo != 0) {
        pglDeleteBuffers(1, &gFallEbo);
        gFallEbo = 0;
    }
    if (gFallVbo != 0) {
        pglDeleteBuffers(1, &gFallVbo);
        gFallVbo = 0;
    }
    if (gFallVao != 0) {
        pglDeleteVertexArrays(1, &gFallVao);
        gFallVao = 0;
    }
}

Grid::LookedAtResult Grid::QueryLookedAt(const Camera& camera, float maxDistance) const {
    return FindLookedAt(camera.position, camera.Forward(), maxDistance);
}

void Grid::Draw(Shader& shader, const AtlasTexture& atlas,
                const glm::mat4& projection, const glm::mat4& view,
                const glm::mat4& lightSpaceMatrix, TransparentRenderQueue* transparentQueue,
                const LightingRenderer* lightingRenderer, const LightingFrame* lightingFrame) {
    if (!registry_) return;

    shader.Use();
    shader.SetInt("uAtlas", 0);
    atlas.Bind(GL_TEXTURE0);

    shader.SetInt("uShadowMap", 1);
    shader.SetMat4("uLightSpaceMatrix", glm::value_ptr(lightSpaceMatrix));
    const glm::mat4 cameraTransform = glm::inverse(view);
    glm::vec3 cameraRight(cameraTransform[0]);
    cameraRight.y = 0.0f;
    if (glm::dot(cameraRight, cameraRight) < 1e-8f) cameraRight = glm::vec3(1.0f, 0.0f, 0.0f);
    else cameraRight = glm::normalize(cameraRight);
    glm::vec3 cameraForward(-cameraTransform[2]);
    cameraForward.y = 0.0f;
    if (glm::dot(cameraForward, cameraForward) < 1e-8f) cameraForward = glm::vec3(0.0f, 0.0f, -1.0f);
    else cameraForward = glm::normalize(cameraForward);
    shader.SetVec3("uCameraRight", cameraRight.x, cameraRight.y, cameraRight.z);
    shader.SetVec3("uCameraUp", 0.0f, 1.0f, 0.0f);
    shader.SetVec3("uCameraForward", cameraForward.x, cameraForward.y, cameraForward.z);

    const glm::mat4 pv     = projection * view;
    const Frustum frustum(pv);
    if (meshFrame_ == 0) RebuildDirtyMeshes(atlas);
    TransparentRenderQueue localQueue;
    TransparentRenderQueue& queue = transparentQueue ? *transparentQueue : localQueue;
    struct VisibleChunk {
        Chunk* chunk;
        glm::ivec3 origin;
        int lightOffset = -1;
        int lightCount = 0;
    };
    std::vector<VisibleChunk> visible;
    std::vector<std::uint32_t> lightIndices;
    const size_t lightIndexCapacity = lightingRenderer && lightingFrame && !lightingFrame->points.empty()
        ? lightingRenderer->ChunkLightIndexCapacity() : 0;

    for (auto& [coord, chunk] : chunks_) {
        if (chunk->IndexCount() == 0) continue;
        const glm::vec3 chunkOrigin(coord * Chunk::kSize);
        if (!frustum.Intersects(chunkOrigin + chunk->MeshMin(), chunkOrigin + chunk->MeshMax())) continue;

        const glm::ivec3 origin = coord * Chunk::kSize;
        VisibleChunk entry{chunk.get(), origin};
        if (lightingRenderer && lightingFrame && !lightingFrame->points.empty() && chunk->CanCullLights()) {
            entry.lightOffset = static_cast<int>(lightIndices.size());
            // Cube UVs map 32 texels to one world unit. The padding covers texel-center
            // reconstruction and floating-point rounding at the mesh boundary.
            const glm::vec3 padding(1.0f);
            LightingRenderer::AppendAffectingLights(*lightingFrame,
                glm::vec3(origin) + chunk->MeshMin() - padding,
                glm::vec3(origin) + chunk->MeshMax() + padding, lightIndices);
            if (lightIndices.size() > lightIndexCapacity) {
                lightIndices.resize(static_cast<size_t>(entry.lightOffset));
                entry.lightOffset = -1;
            } else {
                entry.lightCount = static_cast<int>(lightIndices.size() - static_cast<size_t>(entry.lightOffset));
            }
        }
        visible.push_back(entry);
    }
    if (lightingRenderer && lightingFrame && !lightingFrame->points.empty())
        lightingRenderer->UploadChunkLightIndices(lightIndices);
    for (const VisibleChunk& entry : visible) {
        Chunk* chunk = entry.chunk;
        const glm::ivec3 origin = entry.origin;
        const glm::mat4 model  = glm::translate(glm::mat4(1.0f), glm::vec3(origin));
        const glm::mat4 mvp    = pv * model;
        shader.SetMat4("uMVP", glm::value_ptr(mvp));
        shader.SetMat4("uModel", glm::value_ptr(model));
        chunk->DrawOpaque(shader, entry.lightOffset, entry.lightCount);
        chunk->QueueTransparentFaces(queue, shader, origin, entry.lightOffset, entry.lightCount);
    }

    if (!visible.empty()) {
        const GLboolean cullEnabled = glIsEnabled(GL_CULL_FACE);
        GLint depthFunc;
        glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
        glDisable(GL_CULL_FACE);
        if (depthFunc == GL_LESS) glDepthFunc(GL_LEQUAL);
        for (const VisibleChunk& entry : visible) {
            Chunk* chunk = entry.chunk;
            if (!chunk->HasCutoutFaces()) continue;
            const glm::ivec3 origin = entry.origin;
            const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(origin));
            shader.SetMat4("uMVP", glm::value_ptr(pv * model));
            shader.SetMat4("uModel", glm::value_ptr(model));
            chunk->DrawCutout(shader, entry.lightOffset, entry.lightCount);
        }
        shader.SetInt("uUseChunkLightList", 0);
        if (depthFunc == GL_LESS) glDepthFunc(GL_LESS);
        if (cullEnabled) glEnable(GL_CULL_FACE);
    }
    if (!transparentQueue) localQueue.Draw(atlas, projection, view);
}

void Grid::DrawShadowMap(Shader& shader, const AtlasTexture& atlas, const glm::mat4& lightSpaceMatrix) {
    if (!registry_) return;

    shader.Use();
    shader.SetInt("uUseAtlas", 1);
    shader.SetInt("uAtlas", 0);
    shader.SetVec2("uTileSize",
                   static_cast<float>(MeshConstants::kTilePixelSize) / static_cast<float>(atlas.Width() > 0 ? atlas.Width() : 1),
                   static_cast<float>(MeshConstants::kTilePixelSize) / static_cast<float>(atlas.Height() > 0 ? atlas.Height() : 1));
    atlas.Bind(GL_TEXTURE0);
    const Frustum frustum(lightSpaceMatrix);
    if (meshFrame_ == 0) RebuildDirtyMeshes(atlas);

    for (auto& [coord, chunk] : chunks_) {
        if (chunk->IndexCount() == 0) continue;
        const glm::vec3 chunkOrigin(coord * Chunk::kSize);
        if (!frustum.Intersects(chunkOrigin + chunk->MeshMin(), chunkOrigin + chunk->MeshMax())) continue;

        const glm::ivec3 origin = coord * Chunk::kSize;
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(origin));
        const glm::mat4 lightMvp = lightSpaceMatrix * model;
        shader.SetMat4("uLightMVP", glm::value_ptr(lightMvp));
        chunk->DrawShadow(shader);
    }
}

Grid::LookedAtResult Grid::FindLookedAt(const glm::vec3& rayOrigin, const glm::vec3& rayDirection,
                                          float maxDistance) const {
    LookedAtResult result;

    const glm::vec3 o = rayOrigin + glm::vec3(0.5f);

    int ix = static_cast<int>(std::floor(o.x));
    int iy = static_cast<int>(std::floor(o.y));
    int iz = static_cast<int>(std::floor(o.z));

    const int stepX = (rayDirection.x >= 0.0f) ? 1 : -1;
    const int stepY = (rayDirection.y >= 0.0f) ? 1 : -1;
    const int stepZ = (rayDirection.z >= 0.0f) ? 1 : -1;

    const float tDeltaX = (rayDirection.x != 0.0f) ? std::abs(1.0f / rayDirection.x) : 1e30f;
    const float tDeltaY = (rayDirection.y != 0.0f) ? std::abs(1.0f / rayDirection.y) : 1e30f;
    const float tDeltaZ = (rayDirection.z != 0.0f) ? std::abs(1.0f / rayDirection.z) : 1e30f;

    const float fxo = o.x - std::floor(o.x);
    const float fyo = o.y - std::floor(o.y);
    const float fzo = o.z - std::floor(o.z);
    float tMaxX = (stepX > 0) ? (1.0f - fxo) * tDeltaX : fxo * tDeltaX;
    float tMaxY = (stepY > 0) ? (1.0f - fyo) * tDeltaY : fyo * tDeltaY;
    float tMaxZ = (stepZ > 0) ? (1.0f - fzo) * tDeltaZ : fzo * tDeltaZ;

    int lastAxis = -1;

    for (;;) {
        const glm::ivec3 pos{ix, iy, iz};
        if (HasBlockAt(pos)) {
            const uint32_t id = GetBlockID(pos);
            const BlockData* data = registry_ ? registry_->Get(id) : nullptr;
            const float height = data ? data->layers.Height(GetBlockLayers(pos)) : 1.0f;
            if (height < 1.0f) {
                const glm::vec3 low = glm::vec3(pos) - glm::vec3(0.5f);
                const glm::vec3 high = low + glm::vec3(1.0f, height, 1.0f);
                float distance = 0.0f;
                if (IntersectRayAabb(rayOrigin, rayDirection, low, high, maxDistance, distance)) {
                    const glm::vec3 p = rayOrigin + rayDirection * distance;
                    const float distances[] = {std::abs(p.x - high.x), std::abs(p.x - low.x),
                                               std::abs(p.y - high.y), std::abs(p.y - low.y),
                                               std::abs(p.z - high.z), std::abs(p.z - low.z)};
                    result.hit = true;
                    result.blockPos = pos;
                    result.blockID = id;
                    result.blockData = data;
                    result.faceIndex = static_cast<int>(std::min_element(distances, distances + 6) - distances);
                    return result;
                }
            } else {
                result.hit      = true;
                result.blockPos = pos;
                result.blockID  = id;
                result.blockData = data;

                switch (lastAxis) {
                    case 0: result.faceIndex = (stepX > 0) ? 1 : 0; break;
                    case 1: result.faceIndex = (stepY > 0) ? 3 : 2; break;
                    case 2: result.faceIndex = (stepZ > 0) ? 5 : 4; break;
                    default: {
                        const glm::vec3 lp = rayOrigin - glm::vec3(pos);
                        const float ax = std::abs(lp.x), ay = std::abs(lp.y), az = std::abs(lp.z);
                        if      (ax >= ay && ax >= az) result.faceIndex = (lp.x > 0.0f) ? 0 : 1;
                        else if (ay >= az)             result.faceIndex = (lp.y > 0.0f) ? 2 : 3;
                        else                           result.faceIndex = (lp.z > 0.0f) ? 4 : 5;
                        break;
                    }
                }
                return result;
            }
        }

        if (tMaxX < tMaxY && tMaxX < tMaxZ) {
            if (tMaxX > maxDistance) break;
            ix += stepX;
            tMaxX += tDeltaX;
            lastAxis = 0;
        } else if (tMaxY < tMaxZ) {
            if (tMaxY > maxDistance) break;
            iy += stepY;
            tMaxY += tDeltaY;
            lastAxis = 1;
        } else {
            if (tMaxZ > maxDistance) break;
            iz += stepZ;
            tMaxZ += tDeltaZ;
            lastAxis = 2;
        }
    }

    return result;
}

void Grid::DrawWireframe(Shader& shader,
                         const glm::mat4& projection, const glm::mat4& view) const {
    if (chunks_.empty()) return;

    shader.Use();
    shader.SetVec4("uColor", 0.23f, 0.55f, 1.0f, 1.0f);

    glPolygonMode(GL_FRONT_AND_BACK, GL_LINE);
    glLineWidth(1.0f);

    for (const auto& [coord, chunk] : chunks_) {
        if (chunk->IsEmpty()) continue;
        const glm::ivec3 origin = coord * Chunk::kSize;
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(origin));
        const glm::mat4 mvp = projection * view * model;
        shader.SetMat4("uMVP", glm::value_ptr(mvp));
        chunk->DrawWireframe();
    }

    glPolygonMode(GL_FRONT_AND_BACK, GL_FILL);
}

void Grid::DrawLookedAtBlock(Shader& shader, const Camera& camera,
                              const glm::mat4& projection, const glm::mat4& view) const {
    if (chunks_.empty() || !InitializeWireframeMesh()) {
        return;
    }

    const LookedAtResult hit = FindLookedAt(camera.position, camera.Forward(), 8.0f);
    if (!hit.hit) {
        return;
    }

    const float height = hit.blockData ? hit.blockData->layers.Height(GetBlockLayers(hit.blockPos)) : 1.0f;
    glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(hit.blockPos) +
                                     glm::vec3(0, (height - 1.0f) * 0.5f, 0));
    model = glm::scale(model, glm::vec3(1.01f, height * 1.01f, 1.01f));
    const glm::mat4 mvp = projection * view * model;
    shader.Use();
    shader.SetMat4("uMVP", glm::value_ptr(mvp));
    shader.SetVec4("uColor", 1.0f, 0.35f, 0.82f, 1.0f);

    pglBindVertexArray(gWireframeVao);
    glLineWidth(2.0f);
    glDrawArrays(GL_LINES, 0, 24);
    glLineWidth(1.0f);
    pglBindVertexArray(0);
}

void Grid::DrawLookedAtFace(Shader& shader, const Camera& camera,
                             const glm::mat4& projection, const glm::mat4& view) const {
    if (chunks_.empty() || !InitializeFaceMesh()) {
        return;
    }


    const LookedAtResult hit = FindLookedAt(camera.position, camera.Forward(), 8.0f);
    if (!hit.hit || hit.faceIndex < 0) {
        return;
    }

    const float height = hit.blockData ? hit.blockData->layers.Height(GetBlockLayers(hit.blockPos)) : 1.0f;
    glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(hit.blockPos) +
                                     glm::vec3(0, (height - 1.0f) * 0.5f, 0));
    model = glm::scale(model, glm::vec3(1.0f, height, 1.0f));
    const glm::mat4 mvp = projection * view * model;
    shader.Use();
    shader.SetMat4("uMVP", glm::value_ptr(mvp));
    shader.SetVec4("uColor", 1.0f, 0.9f, 0.1f, 1.0f);

    pglBindVertexArray(gFaceVao);
    glLineWidth(3.0f);
    glDrawArrays(GL_LINE_LOOP, hit.faceIndex * 4, 4);
    glLineWidth(1.0f);
    pglBindVertexArray(0);
}

void Grid::DrawFloatBlocks(const std::vector<FloatBlock>& blocks,
                           Shader& shader, const AtlasTexture& atlas,
                           const glm::mat4& projection, const glm::mat4& view,
                           const glm::mat4& lightSpaceMatrix) {
    if (blocks.empty() || !registry_) return;
    if (!InitFallMesh()) return;
    const Frustum frustum(projection * view);

    shader.Use();
    shader.SetInt("uAtlas", 0);
    shader.SetInt("uNativeUV", 0);
    atlas.Bind(GL_TEXTURE0);

    shader.SetInt("uShadowMap", 1);
    shader.SetMat4("uLightSpaceMatrix", glm::value_ptr(lightSpaceMatrix));

    struct FaceLayout { int N, normalDir, U, V; bool flipU, flipV; };
    static constexpr FaceLayout kFaces[6] = {
        {2, +1, 0, 1, false, false},  // Front  (+Z)
        {2, -1, 0, 1, true,  false},  // Back   (-Z)
        {0, -1, 2, 1, false, false},  // Left   (-X)
        {0, +1, 2, 1, true,  false},  // Right  (+X)
        {1, +1, 0, 2, false, true },  // Top    (+Y)
        {1, -1, 0, 2, false, false},  // Bottom (-Y)
    };

    pglBindVertexArray(gFallVao);

    for (const FloatBlock& fb : blocks) {
        if (!frustum.Intersects(fb.pos - glm::vec3(0.5f), fb.pos + glm::vec3(0.5f))) continue;
        const BlockData* data = registry_->Get(fb.blockID);
        if (!data) continue;

        const AtlasTexture& texture = data->Texture(atlas);
        if (data->customAtlas && data->customAtlas->TextureID() == 0 &&
            !data->customAtlas->LoadFromFile(data->customTextureFile))
            throw std::runtime_error("Could not upload custom atlas for block " + data->name);
        texture.Bind(GL_TEXTURE0);
        if (data->materialTextures) data->materialTextures->Bind(shader, texture);
        else MaterialTextures::Disable(shader);
        const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, texture.Width()));
        const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, texture.Height()));
        shader.SetVec2("uTileSize", tileW, tileH);
        const float height = data->layers.Height(fb.layers);
        float verts[24 * 10];
        int idx = 0;

        for (int f = 0; f < 6; ++f) {
            const FaceLayout& fi = kFaces[f];
            const FaceTile& tile = data->faceTiles[static_cast<size_t>(f)];
            const float tU0 = tile.x * tileW;
            const float tV0 = tile.y * tileH;
            const float uvCorners[4][2] = {
                {tU0,        tV0 + tileH},
                {tU0 + tileW, tV0 + tileH},
                {tU0 + tileW, tV0        },
                {tU0,        tV0        },
            };
            const float dFace = fi.normalDir * 0.5f;

            for (int v = 0; v < 4; ++v) {
                const bool hiU = fi.flipU ? (v == 0 || v == 3) : (v == 1 || v == 2);
                const bool hiV = fi.flipV ? (v == 0 || v == 1) : (v == 2 || v == 3);
                glm::vec3 pos(0.0f);
                pos[fi.N] = dFace;
                pos[fi.U] = hiU ? 0.5f : -0.5f;
                pos[fi.V] = hiV ? 0.5f : -0.5f;
                verts[idx++] = pos.x;
                verts[idx++] = pos.y;
                verts[idx++] = pos.z;
                verts[idx++] = uvCorners[v][0];
                verts[idx++] = fi.V == 1 && hiV
                    ? tV0 + (1.0f - height) * tileH : uvCorners[v][1];
                verts[idx++] = tU0;
                verts[idx++] = tV0;
                glm::vec3 normal(0.0f);
                normal[fi.N] = static_cast<float>(fi.normalDir);
                verts[idx++] = normal.x;
                verts[idx++] = normal.y;
                verts[idx++] = normal.z;
            }
        }

        pglBindBuffer(GL_ARRAY_BUFFER, gFallVbo);
        pglBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);

        glm::mat4 model = glm::translate(glm::mat4(1.0f), fb.pos + glm::vec3(0, (height - 1.0f) * 0.5f, 0));
        model = glm::scale(model, glm::vec3(1.0f, height, 1.0f));
        const glm::mat4 mvp   = projection * view * model;
        shader.SetMat4("uMVP", glm::value_ptr(mvp));
        shader.SetMat4("uModel", glm::value_ptr(model));

        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, reinterpret_cast<void*>(0));
    }

    pglBindVertexArray(0);
}

void Grid::DrawFloatBlocksShadow(const std::vector<FloatBlock>& blocks,
                                 Shader& shadowShader, const AtlasTexture& atlas,
                                 const glm::mat4& lightSpaceMatrix) {
    if (blocks.empty()) return;
    if (!InitFallMesh()) return;
    const Frustum frustum(lightSpaceMatrix);

    struct FaceLayout { int N, normalDir, U, V; bool flipU, flipV; };
    static constexpr FaceLayout kFaces[6] = {
        {2, +1, 0, 1, false, false},  // Front  (+Z)
        {2, -1, 0, 1, true,  false},  // Back   (-Z)
        {0, -1, 2, 1, false, false},  // Left   (-X)
        {0, +1, 2, 1, true,  false},  // Right  (+X)
        {1, +1, 0, 2, false, true },  // Top    (+Y)
        {1, -1, 0, 2, false, false},  // Bottom (-Y)
    };

    shadowShader.Use();
    shadowShader.SetInt("uUseAtlas", 1);
    shadowShader.SetInt("uAtlas", 0);
    shadowShader.SetInt("uNativeUV", 0);
    pglBindVertexArray(gFallVao);

    for (const FloatBlock& fb : blocks) {
        if (!frustum.Intersects(fb.pos - glm::vec3(0.5f), fb.pos + glm::vec3(0.5f))) continue;
        const BlockData* data = registry_ ? registry_->Get(fb.blockID) : nullptr;
        if (!data) continue;
        const AtlasTexture& texture = data->Texture(atlas);
        if (data->customAtlas && data->customAtlas->TextureID() == 0 &&
            !data->customAtlas->LoadFromFile(data->customTextureFile))
            throw std::runtime_error("Could not upload custom atlas for block " + data->name);
        texture.Bind(GL_TEXTURE0);
        const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, texture.Width()));
        const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, texture.Height()));
        shadowShader.SetVec2("uTileSize", tileW, tileH);
        const float height = data->layers.Height(fb.layers);
        float verts[24 * 10];
        int idx = 0;

        for (int f = 0; f < 6; ++f) {
            const FaceLayout& fi = kFaces[f];
            const FaceTile& tile = data->faceTiles[static_cast<size_t>(f)];
            const float u0 = tile.x * tileW;
            const float v0 = tile.y * tileH;
            const float dFace = fi.normalDir * 0.5f;

            for (int v = 0; v < 4; ++v) {
                const bool hiU = fi.flipU ? (v == 0 || v == 3) : (v == 1 || v == 2);
                const bool hiV = fi.flipV ? (v == 0 || v == 1) : (v == 2 || v == 3);
                glm::vec3 pos(0.0f);
                pos[fi.N] = dFace;
                pos[fi.U] = hiU ? 0.5f : -0.5f;
                pos[fi.V] = hiV ? 0.5f : -0.5f;
                verts[idx++] = pos.x;
                verts[idx++] = pos.y;
                verts[idx++] = pos.z;
                verts[idx++] = u0 + ((v == 1 || v == 2) ? tileW : 0.0f);
                verts[idx++] = fi.V == 1 && hiV
                    ? v0 + (1.0f - height) * tileH
                    : v0 + ((v == 0 || v == 1) ? tileH : 0.0f);
                verts[idx++] = u0;
                verts[idx++] = v0;
                glm::vec3 normal(0.0f);
                normal[fi.N] = static_cast<float>(fi.normalDir);
                verts[idx++] = normal.x;
                verts[idx++] = normal.y;
                verts[idx++] = normal.z;
            }
        }

        pglBindBuffer(GL_ARRAY_BUFFER, gFallVbo);
        pglBufferData(GL_ARRAY_BUFFER, sizeof(verts), verts, GL_DYNAMIC_DRAW);

        glm::mat4 model = glm::translate(glm::mat4(1.0f), fb.pos + glm::vec3(0, (height - 1.0f) * 0.5f, 0));
        model = glm::scale(model, glm::vec3(1.0f, height, 1.0f));
        const glm::mat4 lightMvp = lightSpaceMatrix * model;
        shadowShader.SetMat4("uLightMVP", glm::value_ptr(lightMvp));

        glDrawElements(GL_TRIANGLES, 36, GL_UNSIGNED_INT, reinterpret_cast<void*>(0));
    }

    pglBindVertexArray(0);
}
