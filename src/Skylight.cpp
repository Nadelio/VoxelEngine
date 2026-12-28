#include "Skylight.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <stdexcept>
#include <unordered_map>
#include <utility>

#include "AtlasTexture.hpp"
#include "Grid.hpp"

namespace {
constexpr int kSize = 16;
constexpr std::size_t kPageVolume = kSize * kSize * kSize;
constexpr std::uint8_t kBlocked = 255;
const glm::ivec3 kDirections[] = {
    {1, 0, 0}, {-1, 0, 0}, {0, 1, 0},
    {0, -1, 0}, {0, 0, 1}, {0, 0, -1}
};

int FloorDiv(int value) {
    return value / kSize - (value % kSize < 0 ? 1 : 0);
}

std::size_t LocalIndex(glm::ivec3 local) {
    return static_cast<std::size_t>(local.x + kSize * (local.z + kSize * local.y));
}

std::pair<glm::ivec3, glm::ivec3> ModelChunkBounds(glm::ivec3 pos, const BlockData& block) {
    glm::dvec3 minPos(pos), maxPos(pos);
    for (const auto& vertex : block.customModelVertices) {
        const glm::dvec3 point = glm::dvec3(pos) + glm::dvec3(vertex.position);
        if (!std::isfinite(point.x) || !std::isfinite(point.y) || !std::isfinite(point.z))
            throw std::runtime_error("Custom block model has invalid skylight bounds.");
        minPos = glm::min(minPos, point);
        maxPos = glm::max(maxPos, point);
    }
    minPos = glm::floor(minPos + 0.5);
    maxPos = glm::floor(maxPos + 0.5);
    const double lowest = (std::numeric_limits<int>::min)();
    const double highest = (std::numeric_limits<int>::max)();
    if (minPos.x < lowest || minPos.y < lowest || minPos.z < lowest ||
        maxPos.x > highest || maxPos.y > highest || maxPos.z > highest)
        throw std::runtime_error("Custom block model exceeds the skylight coordinate range.");
    return {Skylight::ChunkCoord(glm::ivec3(minPos)), Skylight::ChunkCoord(glm::ivec3(maxPos))};
}

PFNGLGENBUFFERSPROC genBuffers = nullptr;
PFNGLDELETEBUFFERSPROC deleteBuffers = nullptr;
PFNGLBINDBUFFERPROC bindBuffer = nullptr;
PFNGLBUFFERDATAPROC bufferData = nullptr;
PFNGLBUFFERSUBDATAPROC bufferSubData = nullptr;
PFNGLTEXBUFFERPROC texBuffer = nullptr;

void LoadGL() {
    if (genBuffers) return;
    auto gen = reinterpret_cast<PFNGLGENBUFFERSPROC>(SDL_GL_GetProcAddress("glGenBuffers"));
    auto del = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteBuffers"));
    auto bind = reinterpret_cast<PFNGLBINDBUFFERPROC>(SDL_GL_GetProcAddress("glBindBuffer"));
    auto data = reinterpret_cast<PFNGLBUFFERDATAPROC>(SDL_GL_GetProcAddress("glBufferData"));
    auto subData = reinterpret_cast<PFNGLBUFFERSUBDATAPROC>(SDL_GL_GetProcAddress("glBufferSubData"));
    auto tex = reinterpret_cast<PFNGLTEXBUFFERPROC>(SDL_GL_GetProcAddress("glTexBuffer"));
    if (!gen || !del || !bind || !data || !subData || !tex)
        throw std::runtime_error("Skylight OpenGL buffer functions unavailable.");
    genBuffers = gen;
    deleteBuffers = del;
    bindBuffer = bind;
    bufferData = data;
    bufferSubData = subData;
    texBuffer = tex;
}
}

Skylight::~Skylight() {
    if (pageTexture_) glDeleteTextures(1, &pageTexture_);
    if (lightTexture_) glDeleteTextures(1, &lightTexture_);
    if (pageBuffer_ && deleteBuffers) deleteBuffers(1, &pageBuffer_);
    if (lightBuffer_ && deleteBuffers) deleteBuffers(1, &lightBuffer_);
}

std::size_t Skylight::Hash::operator()(const glm::ivec3& position) const noexcept {
    return static_cast<std::uint32_t>(position.x) * 73856093u ^
           static_cast<std::uint32_t>(position.y) * 19349663u ^
           static_cast<std::uint32_t>(position.z) * 83492791u;
}

std::size_t Skylight::ColumnHash::operator()(const glm::ivec2& position) const noexcept {
    return static_cast<std::uint32_t>(position.x) * 73856093u ^
           static_cast<std::uint32_t>(position.y) * 83492791u;
}

glm::ivec3 Skylight::ChunkCoord(glm::ivec3 position) {
    return {FloorDiv(position.x), FloorDiv(position.y), FloorDiv(position.z)};
}

std::uint32_t Skylight::Neighbor(const std::vector<Page>& pages, std::uint32_t index, int direction) {
    const std::uint32_t page = index / kPageVolume;
    const std::uint32_t local = index % kPageVolume;
    const int x = local % kSize;
    const int z = (local / kSize) % kSize;
    const int y = local / (kSize * kSize);
    const int coordinate = direction < 2 ? x : direction < 4 ? y : z;
    const int step = direction < 2 ? 1 : direction < 4 ? kSize * kSize : kSize;
    const bool positive = (direction % 2) == 0;
    if ((positive && coordinate < kSize - 1) || (!positive && coordinate > 0))
        return positive ? index + step : index - step;
    const int nextPage = pages[page].neighbors[direction];
    if (nextPage < 0) return (std::numeric_limits<std::uint32_t>::max)();
    const int nextLocal = static_cast<int>(local) + (positive ? -15 : 15) * step;
    return static_cast<std::uint32_t>(nextPage * kPageVolume + nextLocal);
}

void Skylight::AddPages(std::vector<Page>& pages,
                       std::unordered_map<glm::ivec3, std::uint32_t, Hash>& indices, glm::ivec3 center) {
    constexpr int minPage = (std::numeric_limits<int>::min)() / kSize;
    constexpr int maxPage = (std::numeric_limits<int>::max)() / kSize;
    if (center.x < minPage || center.y < minPage || center.z < minPage ||
        center.x > maxPage || center.y > maxPage || center.z > maxPage)
        throw std::runtime_error("Skylight target exceeds the coordinate range.");
    for (int y = -1; y <= 1; ++y)
        for (int z = -1; z <= 1; ++z)
            for (int x = -1; x <= 1; ++x) {
                const glm::ivec3 coord = center + glm::ivec3(x, y, z);
                if (coord.x < minPage || coord.y < minPage || coord.z < minPage ||
                    coord.x > maxPage || coord.y > maxPage || coord.z > maxPage)
                    continue;
                if (indices.count(coord)) continue;
                if (pages.size() >= (std::numeric_limits<std::uint32_t>::max)() / kPageVolume)
                    throw std::runtime_error("Skylight world exceeds the supported page count.");
                indices.emplace(coord, static_cast<std::uint32_t>(pages.size()));
                pages.push_back({coord, {}});
            }
}

void Skylight::LinkPages(std::vector<Page>& pages,
                        const std::unordered_map<glm::ivec3, std::uint32_t, Hash>& indices) {
    for (Page& page : pages)
        for (int d = 0; d < 6; ++d) {
            const auto found = indices.find(page.coord + kDirections[d]);
            page.neighbors[d] = found == indices.end() ? -1 : static_cast<int>(found->second);
        }
}

void Skylight::Propagate(const std::vector<Page>& pages, std::vector<std::uint8_t>& light,
                         std::vector<std::uint32_t>& queue) {
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const std::uint32_t index = queue[head];
        if (light[index] <= 1) continue;
        const std::uint8_t nextLevel = light[index] - 1;
        for (int d = 0; d < 6; ++d) {
            const auto next = Neighbor(pages, index, d);
            if (next != (std::numeric_limits<std::uint32_t>::max)() && light[next] < nextLevel) {
                light[next] = nextLevel;
                queue.push_back(next);
            }
        }
    }
}

bool Skylight::TargetCovered(glm::ivec3 coord) const {
    if (centers_.count(coord)) return true;
    constexpr int minPage = (std::numeric_limits<int>::min)() / kSize;
    constexpr int maxPage = (std::numeric_limits<int>::max)() / kSize;
    if (coord.x < minPage || coord.y < minPage || coord.z < minPage ||
        coord.x > maxPage || coord.y > maxPage || coord.z > maxPage)
        return false;
    for (int y = -1; y <= 1; ++y)
        for (int z = -1; z <= 1; ++z)
            for (int x = -1; x <= 1; ++x) {
                const glm::ivec3 page = coord + glm::ivec3(x, y, z);
                if (page.x < minPage || page.y < minPage || page.z < minPage ||
                    page.x > maxPage || page.y > maxPage || page.z > maxPage)
                    continue;
                if (!pageIndices_.count(page)) return false;
            }
    return true;
}

void Skylight::ExpandTargets(const std::vector<glm::ivec3>& targetChunks) {
    fullUpload_ = true;
    dirtyPages_.clear();
    const std::size_t firstPage = pages_.size();
    for (glm::ivec3 coord : targetChunks)
        if (!TargetCovered(coord)) AddPages(pages_, pageIndices_, coord);
    centers_.insert(targetChunks.begin(), targetChunks.end());
    LinkPages(pages_, pageIndices_);
    const auto firstCell = static_cast<std::uint32_t>(firstPage * kPageVolume);
    light_.resize(pages_.size() * kPageVolume, 0);
    // All occupied chunks were included in the initial rebuild; added pages contain only air.
    for (std::size_t p = firstPage; p < pages_.size(); ++p) {
        const glm::ivec3 origin = pages_[p].coord * kSize;
        for (int z = 0; z < kSize; ++z)
            for (int x = 0; x < kSize; ++x) {
                const auto top = columnTop_.find({origin.x + x, origin.z + z});
                for (int y = 0; y < kSize; ++y)
                    if (top == columnTop_.end() || origin.y + y > top->second)
                        light_[p * kPageVolume + LocalIndex({x, y, z})] = 15;
            }
    }
    std::vector<std::uint32_t> queue;
    for (std::uint32_t index = firstCell; index < light_.size(); ++index) {
        for (int d = 0; d < 6; ++d) {
            const auto next = Neighbor(pages_, index, d);
            if (next == (std::numeric_limits<std::uint32_t>::max)() || light_[next] == kBlocked) continue;
            if (light_[index] == 15) {
                if (light_[next] < 14) {
                    queue.push_back(index);
                    break;
                }
            } else if (light_[next] > 1) {
                light_[index] = std::max(light_[index], static_cast<std::uint8_t>(light_[next] - 1));
            }
        }
        if (light_[index] > 1 && light_[index] < 15) queue.push_back(index);
    }
    Propagate(pages_, light_, queue);
}

bool Skylight::NeedsUpdate(const Grid& grid, const AtlasTexture& atlas,
                           const std::vector<glm::ivec3>& targetChunks) const {
    const BlockRegistry* registry = grid.GetRegistry();
    if (grid_ != &grid || registry_ != registry || gridRevision_ != grid.Revision() ||
        registryRevision_ != (registry ? registry->Revision() : 0) ||
        atlasRevision_ != atlas.Revision())
        return true;
    return std::any_of(targetChunks.begin(), targetChunks.end(),
                       [&](glm::ivec3 coord) { return !TargetCovered(coord); });
}

void Skylight::Rebuild(const Grid& grid, const AtlasTexture& atlas,
                       const std::vector<glm::ivec3>& targetChunks) {
    const BlockRegistry* registry = grid.GetRegistry();
    std::unordered_set<glm::ivec3, Hash> centers(targetChunks.begin(), targetChunks.end());
    std::unordered_map<glm::ivec2, int, ColumnHash> columnTop;
    std::unordered_map<std::uint32_t, bool> opaqueTypes;

    const auto opaque = [&](glm::ivec3 pos, std::uint32_t id) {
        const BlockData* block = registry ? registry->Get(id) : nullptr;
        if (!block) return true;
        if (block->layers.enabled && block->layers.Height(grid.GetBlockLayers(pos)) < 1.0f)
            return false;
        const auto found = opaqueTypes.find(id);
        if (found != opaqueTypes.end()) return found->second;
        const bool fullCube = (block->model == BlockModel::Cube ||
            (block->model == BlockModel::Custom && block->customModelVertices.empty())) &&
            !block->IsSeeThrough(atlas);
        opaqueTypes.emplace(id, fullCube);
        return fullCube;
    };

    grid.VisitBlocks([&](const glm::ivec3& pos, std::uint32_t id) {
        centers.insert(ChunkCoord(pos));
        const BlockData* block = registry ? registry->Get(id) : nullptr;
        if (block && block->model == BlockModel::Custom && !block->customModelVertices.empty()) {
            const auto [first, last] = ModelChunkBounds(pos, *block);
            for (int y = first.y; y <= last.y; ++y)
                for (int z = first.z; z <= last.z; ++z)
                    for (int x = first.x; x <= last.x; ++x)
                        centers.insert({x, y, z});
        }
        if (!opaque(pos, id)) return;
        const glm::ivec2 column(pos.x, pos.z);
        const auto found = columnTop.find(column);
        if (found == columnTop.end()) columnTop.emplace(column, pos.y);
        else found->second = std::max(found->second, pos.y);
    });

    std::vector<Page> pages;
    std::unordered_map<glm::ivec3, std::uint32_t, Hash> indices;
    // Level 15 light travels at most 14 cells, so one neighboring page is sufficient.
    for (glm::ivec3 center : centers) AddPages(pages, indices, center);
    LinkPages(pages, indices);

    std::vector<std::uint8_t> light(pages.size() * kPageVolume, 0);
    for (std::size_t p = 0; p < pages.size(); ++p) {
        const glm::ivec3 origin = pages[p].coord * kSize;
        for (int z = 0; z < kSize; ++z)
            for (int x = 0; x < kSize; ++x) {
                const auto top = columnTop.find({origin.x + x, origin.z + z});
                for (int y = 0; y < kSize; ++y)
                    if (top == columnTop.end() || origin.y + y > top->second)
                        light[p * kPageVolume + LocalIndex({x, y, z})] = 15;
            }
    }
    grid.VisitBlocks([&](const glm::ivec3& pos, std::uint32_t id) {
        if (!opaque(pos, id)) return;
        const glm::ivec3 coord = ChunkCoord(pos);
        const auto page = indices.find(coord);
        light[page->second * kPageVolume + LocalIndex(pos - coord * kSize)] = kBlocked;
    });

    std::vector<std::uint32_t> queue;
    for (std::uint32_t i = 0; i < light.size(); ++i) {
        // Seed shaded air instead of checking six neighbors for every directly lit sky cell.
        if (light[i] != 0) continue;
        for (int d = 0; d < 6; ++d) {
            const auto next = Neighbor(pages, i, d);
            if (next != (std::numeric_limits<std::uint32_t>::max)() && light[next] == 15) {
                light[i] = 14;
                queue.push_back(i);
                break;
            }
        }
    }
    Propagate(pages, light, queue);
    pages_ = std::move(pages);
    light_ = std::move(light);
    pageIndices_ = std::move(indices);
    centers_ = std::move(centers);
    columnTop_ = std::move(columnTop);
    grid_ = &grid;
    registry_ = registry;
    gridRevision_ = grid.Revision();
    registryRevision_ = registry ? registry->Revision() : 0;
    atlasRevision_ = atlas.Revision();
    fullUpload_ = true;
    dirtyPages_.clear();
}

bool Skylight::Update(const Grid& grid, const AtlasTexture& atlas,
                      const std::vector<glm::ivec3>& targetChunks) {
    if (!NeedsUpdate(grid, atlas, targetChunks)) {
        centers_.insert(targetChunks.begin(), targetChunks.end());
        return false;
    }
    const BlockRegistry* registry = grid.GetRegistry();
    if (grid_ == &grid && registry_ == registry && gridRevision_ == grid.Revision() &&
        registryRevision_ == (registry ? registry->Revision() : 0) && atlasRevision_ == atlas.Revision()) {
        ExpandTargets(targetChunks);
        return true;
    }
    std::vector<glm::ivec3> changes;
    const bool full = grid_ != &grid || registry_ != registry ||
        registryRevision_ != (registry ? registry->Revision() : 0) ||
        atlasRevision_ != atlas.Revision() ||
        std::any_of(targetChunks.begin(), targetChunks.end(),
                    [&](glm::ivec3 coord) { return !TargetCovered(coord); }) ||
        !grid.ChangesSince(gridRevision_, changes);
    if (full) {
        Rebuild(grid, atlas, targetChunks);
        return true;
    }
    centers_.insert(targetChunks.begin(), targetChunks.end());

    std::unordered_set<glm::ivec3, Hash> unique(changes.begin(), changes.end());
    for (glm::ivec3 pos : unique) {
        const glm::ivec3 coord = ChunkCoord(pos);
        const BlockData* block = grid.HasBlockAt(pos) && registry ? registry->Get(grid.GetBlockID(pos)) : nullptr;
        if (!TargetCovered(coord)) {
            Rebuild(grid, atlas, targetChunks);
            return true;
        }
        centers_.insert(coord);
        if (block && block->model == BlockModel::Custom && !block->customModelVertices.empty()) {
            const auto [first, last] = ModelChunkBounds(pos, *block);
            for (int y = first.y; y <= last.y; ++y)
                for (int z = first.z; z <= last.z; ++z)
                    for (int x = first.x; x <= last.x; ++x) {
                        const glm::ivec3 modelCoord{x, y, z};
                        if (!TargetCovered(modelCoord)) {
                            Rebuild(grid, atlas, targetChunks);
                            return true;
                        }
                        centers_.insert(modelCoord);
                    }
        }
    }

    // Recompute the changed cells and the 15-cell influence around them. A changed
    // column top also affects every directly exposed cell between the old and new tops.
    std::unordered_set<glm::ivec2, ColumnHash> columns;
    std::int64_t minX = (std::numeric_limits<std::int64_t>::max)();
    std::int64_t minY = minX, minZ = minX;
    std::int64_t maxX = (std::numeric_limits<std::int64_t>::min)();
    std::int64_t maxY = maxX, maxZ = maxX;
    for (glm::ivec3 pos : unique) {
        const glm::ivec3 coord = ChunkCoord(pos);
        const auto page = pageIndices_.find(coord);
        const std::size_t index = page->second * kPageVolume + LocalIndex(pos - coord * kSize);
        const bool exists = grid.HasBlockAt(pos);
        const BlockData* block = exists && registry ? registry->Get(grid.GetBlockID(pos)) : nullptr;
        const bool blocked = exists && (!block ||
            ((block->model == BlockModel::Cube ||
              (block->model == BlockModel::Custom && block->customModelVertices.empty())) &&
             (!block->layers.enabled || block->layers.Height(grid.GetBlockLayers(pos)) >= 1.0f) &&
             !block->IsSeeThrough(atlas)));
        if ((light_[index] == kBlocked) == blocked) continue;
        light_[index] = blocked ? kBlocked : 0;
        columns.insert({pos.x, pos.z});
        minX = std::min(minX, std::int64_t(pos.x) - 15);
        maxX = std::max(maxX, std::int64_t(pos.x) + 15);
        minY = std::min(minY, std::int64_t(pos.y) - 15);
        maxY = std::max(maxY, std::int64_t(pos.y) + 15);
        minZ = std::min(minZ, std::int64_t(pos.z) - 15);
        maxZ = std::max(maxZ, std::int64_t(pos.z) + 15);
    }
    if (columns.empty()) {
        gridRevision_ = grid.Revision();
        return false;
    }

    for (glm::ivec2 column : columns) {
        const auto old = columnTop_.find(column);
        const bool hadTop = old != columnTop_.end();
        const int oldTop = hadTop ? old->second : 0;
        bool hasTop = false;
        int newTop = 0;
        const int chunkX = FloorDiv(column.x), chunkZ = FloorDiv(column.y);
        const int localX = column.x - chunkX * kSize, localZ = column.y - chunkZ * kSize;
        for (std::size_t p = 0; p < pages_.size(); ++p) {
            if (pages_[p].coord.x != chunkX || pages_[p].coord.z != chunkZ) continue;
            for (int y = kSize - 1; y >= 0; --y) {
                if (light_[p * kPageVolume + LocalIndex({localX, y, localZ})] != kBlocked) continue;
                const int worldY = pages_[p].coord.y * kSize + y;
                if (!hasTop || worldY > newTop) newTop = worldY;
                hasTop = true;
                break;
            }
        }
        if (hasTop) columnTop_[column] = newTop;
        else columnTop_.erase(column);
        if (hadTop != hasTop || (hadTop && oldTop != newTop)) {
            if (!hadTop || !hasTop) {
                minY = (std::numeric_limits<std::int64_t>::min)();
                maxY = std::max(maxY, std::int64_t(hadTop ? oldTop : newTop) + 15);
            } else {
                minY = std::min(minY, std::int64_t(std::min(oldTop, newTop)) - 15);
                maxY = std::max(maxY, std::int64_t(std::max(oldTop, newTop)) + 15);
            }
        }
    }

    std::vector<std::uint8_t> inRegion(light_.size(), 0);
    std::vector<std::uint32_t> region;
    for (std::size_t p = 0; p < pages_.size(); ++p) {
        const glm::ivec3 origin = pages_[p].coord * kSize;
        if (std::int64_t(origin.x) > maxX || std::int64_t(origin.x) + 15 < minX ||
            std::int64_t(origin.y) > maxY || std::int64_t(origin.y) + 15 < minY ||
            std::int64_t(origin.z) > maxZ || std::int64_t(origin.z) + 15 < minZ) continue;
        dirtyPages_.push_back(static_cast<std::uint32_t>(p));
        const int firstX = static_cast<int>(std::max<std::int64_t>(origin.x, minX) - origin.x);
        const int firstY = static_cast<int>(std::max<std::int64_t>(origin.y, minY) - origin.y);
        const int firstZ = static_cast<int>(std::max<std::int64_t>(origin.z, minZ) - origin.z);
        const int lastX = static_cast<int>(std::min<std::int64_t>(std::int64_t(origin.x) + 15, maxX) - origin.x);
        const int lastY = static_cast<int>(std::min<std::int64_t>(std::int64_t(origin.y) + 15, maxY) - origin.y);
        const int lastZ = static_cast<int>(std::min<std::int64_t>(std::int64_t(origin.z) + 15, maxZ) - origin.z);
        for (int z = firstZ; z <= lastZ; ++z)
            for (int x = firstX; x <= lastX; ++x) {
                const auto top = columnTop_.find({origin.x + x, origin.z + z});
                for (int y = firstY; y <= lastY; ++y) {
                    const auto index = static_cast<std::uint32_t>(p * kPageVolume + x + kSize * (z + kSize * y));
                    if (light_[index] == kBlocked) continue;
                    light_[index] = top == columnTop_.end() || origin.y + y > top->second ? 15 : 0;
                    // Only shaded air can receive propagated light; direct sky is already maximal.
                    if (light_[index] != 0) continue;
                    inRegion[index] = 1;
                    region.push_back(index);
                }
            }
    }
    std::vector<std::uint32_t> queue;
    for (std::uint32_t index : region) {
        if (light_[index] != 0) continue;
        for (int d = 0; d < 6; ++d) {
            const auto next = Neighbor(pages_, index, d);
            if (next != (std::numeric_limits<std::uint32_t>::max)() &&
                light_[next] != kBlocked && light_[next] > 1)
                light_[index] = std::max(light_[index], static_cast<std::uint8_t>(light_[next] - 1));
        }
        if (light_[index] > 1) queue.push_back(index);
    }
    for (std::size_t head = 0; head < queue.size(); ++head) {
        const std::uint32_t index = queue[head];
        if (light_[index] <= 1) continue;
        const auto value = static_cast<std::uint8_t>(light_[index] - 1);
        for (int d = 0; d < 6; ++d) {
            const auto next = Neighbor(pages_, index, d);
            if (next != (std::numeric_limits<std::uint32_t>::max)() &&
                inRegion[next] && light_[next] < value) {
                light_[next] = value;
                queue.push_back(next);
            }
        }
    }
    gridRevision_ = grid.Revision();
    return true;
}

std::uint8_t Skylight::Level(glm::ivec3 position) const {
    const glm::ivec3 coord = ChunkCoord(position);
    const auto page = pageIndices_.find(coord);
    if (page == pageIndices_.end()) return 15;
    const auto value = light_[page->second * kPageVolume + LocalIndex(position - coord * kSize)];
    return value == kBlocked ? 0 : value;
}

void Skylight::Upload() {
    LoadGL();
    if (!fullUpload_) {
        if (dirtyPages_.empty()) return;
        std::sort(dirtyPages_.begin(), dirtyPages_.end());
        dirtyPages_.erase(std::unique(dirtyPages_.begin(), dirtyPages_.end()), dirtyPages_.end());
        GLint oldBuffer = 0;
        glGetIntegerv(GL_TEXTURE_BUFFER_BINDING, &oldBuffer);
        bindBuffer(GL_TEXTURE_BUFFER, lightBuffer_);
        for (std::size_t i = 0; i < dirtyPages_.size();) {
            const std::size_t first = dirtyPages_[i++];
            std::size_t last = first;
            while (i < dirtyPages_.size() && dirtyPages_[i] == last + 1)
                last = dirtyPages_[i++];
            const std::size_t offset = first * kPageVolume;
            const std::size_t size = (last - first + 1) * kPageVolume;
            bufferSubData(GL_TEXTURE_BUFFER, static_cast<GLintptr>(offset),
                          static_cast<GLsizeiptr>(size), light_.data() + offset);
        }
        bindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(oldBuffer));
        if (glGetError() != GL_NO_ERROR)
            throw std::runtime_error("Failed to upload incremental skylight data.");
        dirtyPages_.clear();
        return;
    }
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    std::size_t tableSize = 1;
    while (tableSize < pages_.size() * 2) tableSize *= 2;
    if (maxTexels < 1 || light_.size() > static_cast<std::size_t>(maxTexels) ||
        tableSize > static_cast<std::size_t>(maxTexels))
        throw std::runtime_error("Skylight data exceeds the OpenGL texture-buffer capacity.");
    std::vector<glm::ivec4> table(tableSize, glm::ivec4(0));
    for (std::size_t i = 0; i < pages_.size(); ++i) {
        const glm::ivec3 coord = pages_[i].coord;
        std::size_t slot = Hash{}(coord) & (tableSize - 1);
        while (table[slot].w != 0) slot = (slot + 1) & (tableSize - 1);
        table[slot] = glm::ivec4(coord, static_cast<int>(i + 1));
    }
    GLint oldBuffer = 0, oldTexture = 0;
    glGetIntegerv(GL_TEXTURE_BUFFER_BINDING, &oldBuffer);
    glGetIntegerv(GL_TEXTURE_BINDING_BUFFER, &oldTexture);
    if (!pageBuffer_) genBuffers(1, &pageBuffer_);
    if (!lightBuffer_) genBuffers(1, &lightBuffer_);
    if (!pageTexture_) glGenTextures(1, &pageTexture_);
    if (!lightTexture_) glGenTextures(1, &lightTexture_);
    bindBuffer(GL_TEXTURE_BUFFER, pageBuffer_);
    bufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(table.size() * sizeof(glm::ivec4)),
               table.data(), GL_DYNAMIC_DRAW);
    glBindTexture(GL_TEXTURE_BUFFER, pageTexture_);
    texBuffer(GL_TEXTURE_BUFFER, GL_RGBA32I, pageBuffer_);
    const std::uint8_t empty = 15;
    bindBuffer(GL_TEXTURE_BUFFER, lightBuffer_);
    bufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(std::max<std::size_t>(1, light_.size())),
               light_.empty() ? &empty : light_.data(), GL_DYNAMIC_DRAW);
    glBindTexture(GL_TEXTURE_BUFFER, lightTexture_);
    texBuffer(GL_TEXTURE_BUFFER, GL_R8UI, lightBuffer_);
    bindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(oldBuffer));
    glBindTexture(GL_TEXTURE_BUFFER, static_cast<GLuint>(oldTexture));
    if (glGetError() != GL_NO_ERROR)
        throw std::runtime_error("Failed to upload skylight data.");
    fullUpload_ = false;
    dirtyPages_.clear();
}
