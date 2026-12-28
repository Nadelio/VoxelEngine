#pragma once

#include <array>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include <glm/glm.hpp>
#include <SDL3/SDL_opengl.h>

class AtlasTexture;
class Grid;

class Skylight {
public:
    Skylight() = default;
    ~Skylight();
    Skylight(const Skylight&) = delete;
    Skylight& operator=(const Skylight&) = delete;

    static glm::ivec3 ChunkCoord(glm::ivec3 position);
    bool NeedsUpdate(const Grid& grid, const AtlasTexture& atlas,
                     const std::vector<glm::ivec3>& targetChunks) const;
    void Rebuild(const Grid& grid, const AtlasTexture& atlas,
                 const std::vector<glm::ivec3>& targetChunks);
    bool Update(const Grid& grid, const AtlasTexture& atlas,
                const std::vector<glm::ivec3>& targetChunks);
    void Upload();
    std::uint8_t Level(glm::ivec3 position) const;
    GLuint PageTexture() const { return pageTexture_; }
    GLuint LightTexture() const { return lightTexture_; }

private:
    struct Hash {
        std::size_t operator()(const glm::ivec3& position) const noexcept;
    };
    struct Page {
        glm::ivec3 coord;
        std::array<int, 6> neighbors;
    };
    struct ColumnHash {
        std::size_t operator()(const glm::ivec2& position) const noexcept;
    };
    static std::uint32_t Neighbor(const std::vector<Page>& pages, std::uint32_t index, int direction);
    static void AddPages(std::vector<Page>& pages,
                         std::unordered_map<glm::ivec3, std::uint32_t, Hash>& indices, glm::ivec3 center);
    static void LinkPages(std::vector<Page>& pages,
                          const std::unordered_map<glm::ivec3, std::uint32_t, Hash>& indices);
    static void Propagate(const std::vector<Page>& pages, std::vector<std::uint8_t>& light,
                          std::vector<std::uint32_t>& queue);
    bool TargetCovered(glm::ivec3 coord) const;
    void ExpandTargets(const std::vector<glm::ivec3>& targetChunks);

    std::vector<Page> pages_;
    std::vector<std::uint8_t> light_;
    std::unordered_map<glm::ivec3, std::uint32_t, Hash> pageIndices_;
    std::unordered_set<glm::ivec3, Hash> centers_;
    std::unordered_map<glm::ivec2, int, ColumnHash> columnTop_;
    const Grid* grid_ = nullptr;
    const void* registry_ = nullptr;
    std::uint64_t gridRevision_ = 0;
    std::uint64_t registryRevision_ = 0;
    std::uint64_t atlasRevision_ = 0;
    bool fullUpload_ = true;
    std::vector<std::uint32_t> dirtyPages_;
    GLuint pageBuffer_ = 0;
    GLuint lightBuffer_ = 0;
    GLuint pageTexture_ = 0;
    GLuint lightTexture_ = 0;
};
