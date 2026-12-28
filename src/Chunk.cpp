#include "Chunk.hpp"

#include <algorithm>
#include <cstdint>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include <glm/gtc/type_ptr.hpp>
#include "MeshConstants.hpp"
#include "Shader.hpp"
#include "TransparentRenderQueue.hpp"

namespace {
    PFNGLGENVERTEXARRAYSPROC cglGenVertexArrays     = nullptr;
    PFNGLBINDVERTEXARRAYPROC cglBindVertexArray     = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC cglDeleteVertexArrays = nullptr;
    PFNGLGENBUFFERSPROC      cglGenBuffers          = nullptr;
    PFNGLBINDBUFFERPROC      cglBindBuffer          = nullptr;
    PFNGLBUFFERDATAPROC      cglBufferData          = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC    cglVertexAttribPointer   = nullptr;
    PFNGLENABLEVERTEXATTRIBARRAYPROC cglEnableVertexAttribArray = nullptr;
    PFNGLDELETEBUFFERSPROC   cglDeleteBuffers       = nullptr;
    bool gChunkGlLoaded = false;
    
    struct FaceInfo {
        int normalAxis;
        int normalDir;
        int uAxis;
        int vAxis;
        bool flipU;
        bool flipV;
    };

    static constexpr FaceInfo kFaceInfo[6] = {
        {2, +1, 0, 1, false, false},  // 0: Front  (+Z)
        {2, -1, 0, 1, true,  false},  // 1: Back   (-Z)
        {0, -1, 2, 1, false, false},  // 2: Left   (-X)
        {0, +1, 2, 1, true,  false},  // 3: Right  (+X)
        {1, +1, 0, 2, false, true },  // 4: Top    (+Y)
        {1, -1, 0, 2, false, false},  // 5: Bottom (-Y)
    };

    // For each block rotation (upDir), maps geometry face index → FaceTileMap source index.
    // Geometry faces: Front=0(+Z), Back=1(-Z), Left=2(-X), Right=3(+X), Top=4(+Y), Bottom=5(-Y)
    // upDir: 0=+Y(identity), 1=-Y(flipped), 2=+X(R_z -90°), 3=-X(R_z +90°), 4=+Z(R_x +90°), 5=-Z(R_x -90°)
    static constexpr int kFaceRemap[6][6] = {
        {0,1,2,3,4,5},  // 0: +Y up (identity)
        {1,0,2,3,5,4},  // 1: -Y up (upside-down)
        {0,1,5,4,2,3},  // 2: +X up (tilted right)
        {0,1,4,5,3,2},  // 3: -X up (tilted left)
        {4,5,2,3,1,0},  // 4: +Z up (tilted forward)
        {5,4,2,3,0,1},  // 5: -Z up (tilted backward)
    };
}

Chunk::~Chunk() {
    if (cglDeleteBuffers && ebo_ != 0) { cglDeleteBuffers(1, &ebo_); }
    if (cglDeleteBuffers && vbo_ != 0) { cglDeleteBuffers(1, &vbo_); }
    if (cglDeleteVertexArrays && vao_ != 0) { cglDeleteVertexArrays(1, &vao_); }
}

bool Chunk::LoadGLFunctions() {
    if (gChunkGlLoaded) return true;

    cglGenVertexArrays      = reinterpret_cast<PFNGLGENVERTEXARRAYSPROC>    (SDL_GL_GetProcAddress("glGenVertexArrays"));
    cglBindVertexArray      = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>    (SDL_GL_GetProcAddress("glBindVertexArray"));
    cglDeleteVertexArrays   = reinterpret_cast<PFNGLDELETEVERTEXARRAYSPROC> (SDL_GL_GetProcAddress("glDeleteVertexArrays"));
    cglGenBuffers           = reinterpret_cast<PFNGLGENBUFFERSPROC>         (SDL_GL_GetProcAddress("glGenBuffers"));
    cglBindBuffer           = reinterpret_cast<PFNGLBINDBUFFERPROC>         (SDL_GL_GetProcAddress("glBindBuffer"));
    cglBufferData           = reinterpret_cast<PFNGLBUFFERDATAPROC>         (SDL_GL_GetProcAddress("glBufferData"));
    cglVertexAttribPointer  = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(SDL_GL_GetProcAddress("glVertexAttribPointer"));
    cglEnableVertexAttribArray = reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(SDL_GL_GetProcAddress("glEnableVertexAttribArray"));
    cglDeleteBuffers        = reinterpret_cast<PFNGLDELETEBUFFERSPROC>      (SDL_GL_GetProcAddress("glDeleteBuffers"));

    gChunkGlLoaded = cglGenVertexArrays && cglBindVertexArray && cglDeleteVertexArrays &&
                     cglGenBuffers && cglBindBuffer && cglBufferData &&
                     cglVertexAttribPointer && cglEnableVertexAttribArray && cglDeleteBuffers;
    return gChunkGlLoaded;
}

bool Chunk::EnsureGPUResources() {
    if (vao_ != 0) return true;
    if (!LoadGLFunctions()) return false;

    cglGenVertexArrays(1, &vao_);
    cglGenBuffers(1, &vbo_);
    cglGenBuffers(1, &ebo_);

    cglBindVertexArray(vao_);

    cglBindBuffer(GL_ARRAY_BUFFER, vbo_);
    cglBufferData(GL_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);

    cglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    cglBufferData(GL_ELEMENT_ARRAY_BUFFER, 0, nullptr, GL_DYNAMIC_DRAW);

    cglVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE,
                               10 * static_cast<GLsizei>(sizeof(float)), reinterpret_cast<void*>(0));
    cglEnableVertexAttribArray(0);

    cglVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE,
                               10 * static_cast<GLsizei>(sizeof(float)),
                           reinterpret_cast<void*>(3 * sizeof(float)));
    cglEnableVertexAttribArray(1);

    cglVertexAttribPointer(2, 2, GL_FLOAT, GL_FALSE,
                           10 * static_cast<GLsizei>(sizeof(float)),
                           reinterpret_cast<void*>(5 * sizeof(float)));
    cglEnableVertexAttribArray(2);

    cglVertexAttribPointer(3, 3, GL_FLOAT, GL_FALSE,
                           10 * static_cast<GLsizei>(sizeof(float)),
                           reinterpret_cast<void*>(7 * sizeof(float)));
    cglEnableVertexAttribArray(3);

    cglBindVertexArray(0);
    return true;
}

bool Chunk::HasBlock(int lx, int ly, int lz) const {
    return blocks_[lx][ly][lz].exists;
}

uint32_t Chunk::GetBlockID(int lx, int ly, int lz) const {
    return blocks_[lx][ly][lz].blockID;
}

uint8_t Chunk::GetBlockRotation(int lx, int ly, int lz) const {
    return blocks_[lx][ly][lz].rotation;
}

uint8_t Chunk::GetBlockLayers(int lx, int ly, int lz) const {
    return blocks_[lx][ly][lz].layers;
}

void Chunk::SetBlock(int lx, int ly, int lz, uint32_t blockID, uint8_t rotation, uint8_t layers) {
    if (!blocks_[lx][ly][lz].exists) {
        ++blockCount_;
    }
    blocks_[lx][ly][lz].exists   = true;
    blocks_[lx][ly][lz].blockID  = blockID;
    blocks_[lx][ly][lz].rotation = rotation;
    blocks_[lx][ly][lz].layers = layers;
    dirty_ = true;
}

bool Chunk::SetBlockLayers(int lx, int ly, int lz, uint8_t layers) {
    if (!blocks_[lx][ly][lz].exists) return false;
    if (blocks_[lx][ly][lz].layers == layers) return true;
    blocks_[lx][ly][lz].layers = layers;
    dirty_ = true;
    return true;
}

bool Chunk::RemoveBlock(int lx, int ly, int lz) {
    if (!blocks_[lx][ly][lz].exists) return false;
    blocks_[lx][ly][lz].exists = false;
    --blockCount_;
    dirty_ = true;
    return true;
}

bool Chunk::RebuildMesh(glm::ivec3 chunkOrigin, const AtlasTexture& atlas, const BlockRegistry& registry,
                         const std::function<std::optional<Neighbor>(glm::ivec3)>& neighborAtWorld,
                         const std::function<const std::vector<BlockModelVertex>*(glm::ivec3)>& animationAtWorld) {
    std::vector<float>    vertices;
    struct BuildMaterial {
        std::shared_ptr<AtlasTexture> owned;
        const AtlasTexture* atlas;
        std::shared_ptr<MaterialTextures> maps;
        bool nativeUV;
        bool cullLights;
        std::vector<uint32_t> opaque, cutout, transparent;
    };
    std::vector<BuildMaterial> groups;
    canCullLights_ = false;
    const auto materialFor = [&](const BlockData& block) -> size_t {
        const AtlasTexture& texture = block.Texture(atlas);
        const bool native = block.customAtlas && block.model == BlockModel::Custom &&
                            !block.customModelVertices.empty();
        const bool cullLights = block.model == BlockModel::Cube && !block.layers.enabled;
        canCullLights_ |= cullLights;
        for (size_t i = 0; i < groups.size(); ++i)
            if (groups[i].atlas == &texture && groups[i].nativeUV == native &&
                groups[i].cullLights == cullLights && groups[i].maps == block.materialTextures) return i;
        if (block.customAtlas && block.customAtlas->TextureID() == 0 &&
            !block.customAtlas->LoadFromFile(block.customTextureFile))
            throw std::runtime_error("Could not upload custom atlas for block " + block.name);
        groups.push_back({block.customAtlas, &texture, block.materialTextures, native, cullLights, {}, {}, {}});
        return groups.size() - 1;
    };
    transparentFaces_.clear();
    materials_.clear();

    const auto neighborAt = [&](glm::ivec3 pos) -> std::optional<Neighbor> {
        if (pos.x >= 0 && pos.x < kSize && pos.y >= 0 && pos.y < kSize &&
            pos.z >= 0 && pos.z < kSize) {
            const CellData& cell = blocks_[pos.x][pos.y][pos.z];
            if (cell.exists) return Neighbor{cell.blockID, cell.layers};
            return std::nullopt;
        }
        return neighborAtWorld(chunkOrigin + pos);
    };
    const auto heightOf = [](const BlockData& block, uint8_t layers) {
        return block.layers.Height(layers);
    };
    std::vector<std::pair<const BlockData*, bool>> transparency;
    const auto seeThrough = [&](const BlockData& block) {
        for (const auto& entry : transparency)
            if (entry.first == &block) return entry.second;
        const bool result = block.IsSeeThrough(atlas);
        // A lazily uploaded custom atlas can change its alpha metadata during this rebuild.
        if (!block.customAtlas || block.customAtlas->TextureID() != 0)
            transparency.emplace_back(&block, result);
        return result;
    };
    const auto blocksFace = [&](const BlockData& current, const BlockData* other) {
        if (!other) return true;
        if (other->model != BlockModel::Cube && other->model != BlockModel::Custom) return false;
        if (seeThrough(current)) return current.blockID == other->blockID;
        return !seeThrough(*other);
    };

    struct MaskCell {
        bool  exists = false;
        int   tileX  = 0;
        int   tileY  = 0;
        int   renderPass = 0;
        size_t material = 0;
        bool operator==(const MaskCell& o) const {
            return exists == o.exists && (!exists || (tileX == o.tileX && tileY == o.tileY &&
                                                       renderPass == o.renderPass && material == o.material));
        }
    };

    MaskCell mask   [kSize][kSize];
    bool     visited[kSize][kSize];

    glm::ivec3 occupiedMin(kSize), occupiedMax(-1);
    const BlockData* blockTypes[kSize][kSize][kSize]{};
    ForEachBlock([&](int x, int y, int z, uint32_t id, uint8_t) {
        occupiedMin = glm::min(occupiedMin, glm::ivec3(x, y, z));
        occupiedMax = glm::max(occupiedMax, glm::ivec3(x, y, z));
        blockTypes[x][y][z] = registry.Get(id);
    });

    for (int f = 0; f < 6; ++f) {
        const FaceInfo& fi = kFaceInfo[f];
        const int N = fi.normalAxis;
        const int U = fi.uAxis;
        const int V = fi.vAxis;

        for (int d = occupiedMin[N]; d <= occupiedMax[N]; ++d) {
            for (int u = occupiedMin[U]; u <= occupiedMax[U]; ++u) {
            for (int v = occupiedMin[V]; v <= occupiedMax[V]; ++v) {
                int local[3]{};
                local[N] = d; local[U] = u; local[V] = v;
                const CellData& cell = blocks_[local[0]][local[1]][local[2]];
                const BlockData* blockData = blockTypes[local[0]][local[1]][local[2]];
                if (!blockData) { mask[u][v] = {}; continue; }
                if (heightOf(*blockData, cell.layers) < 1.0f ||
                    (blockData->model != BlockModel::Cube &&
                     (blockData->model != BlockModel::Custom ||
                      !blockData->customModelVertices.empty()))) {
                    mask[u][v] = {}; continue;
                }
                int adjacent[3] = {local[0], local[1], local[2]};
                adjacent[N] += fi.normalDir;
                bool neighborExists = false;
                const BlockData* other = nullptr;
                uint8_t neighborLayers = 0;
                if (adjacent[N] >= 0 && adjacent[N] < kSize) {
                    const CellData& neighbor = blocks_[adjacent[0]][adjacent[1]][adjacent[2]];
                    neighborExists = neighbor.exists;
                    other = blockTypes[adjacent[0]][adjacent[1]][adjacent[2]];
                    neighborLayers = neighbor.layers;
                } else if (const auto neighbor = neighborAtWorld(
                               chunkOrigin + glm::ivec3(adjacent[0], adjacent[1], adjacent[2]))) {
                    neighborExists = true;
                    other = registry.Get(neighbor->blockID);
                    neighborLayers = neighbor->layers;
                }
                if (neighborExists && blocksFace(*blockData, other)) {
                    const float neighborHeight = other ? heightOf(*other, neighborLayers) : 1.0f;
                    if (neighborHeight >= 1.0f || f == 4) {
                        mask[u][v] = {}; continue;
                    }
                }

                const uint8_t rot = cell.rotation;
                const int srcFace = (rot < 6) ? kFaceRemap[rot][f] : f;
                const FaceTile& tile = blockData->faceTiles.at(static_cast<std::size_t>(srcFace));
                const size_t material = materialFor(*blockData);
                const int pass = groups[material].atlas->TileHasPartialAlpha(tile.x, tile.y) ? 2 :
                                 (seeThrough(*blockData) ? 1 : 0);
                mask[u][v] = {true, tile.x, tile.y, pass, material};
            }}

            memset(visited, 0, sizeof(visited));

            for (int u0 = occupiedMin[U]; u0 <= occupiedMax[U]; ++u0) {
            for (int v0 = occupiedMin[V]; v0 <= occupiedMax[V]; ++v0) {
                if (!mask[u0][v0].exists || visited[u0][v0]) continue;

                const MaskCell& cell = mask[u0][v0];
                BuildMaterial& material = groups[cell.material];
                const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width()));
                const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height()));

                int W = 1;
                while (u0 + W <= occupiedMax[U] && mask[u0 + W][v0] == cell && !visited[u0 + W][v0])
                    ++W;

                int H = 1;
                for (;;) {
                    if (v0 + H > occupiedMax[V]) break;
                    bool ok = true;
                    for (int w = 0; w < W && ok; ++w)
                        ok = (mask[u0 + w][v0 + H] == cell) && !visited[u0 + w][v0 + H];
                    if (!ok) break;
                    ++H;
                }

                for (int w = 0; w < W; ++w)
                for (int h = 0; h < H; ++h)
                    visited[u0 + w][v0 + h] = true;

                const float tileU0 = static_cast<float>(cell.tileX) * tileW;
                const float tileV0 = static_cast<float>(cell.tileY) * tileH;

                const float uvs[4][2] = {
                    {tileU0,             tileV0 + H * tileH},
                    {tileU0 + W * tileW, tileV0 + H * tileH},
                    {tileU0 + W * tileW, tileV0},
                    {tileU0,             tileV0},
                };

                const float uLow  = static_cast<float>(u0)     - 0.5f;
                const float uHigh = static_cast<float>(u0 + W) - 0.5f;
                const float vLow  = static_cast<float>(v0)     - 0.5f;
                const float vHigh = static_cast<float>(v0 + H) - 0.5f;
                const float dFace = static_cast<float>(d) + fi.normalDir * 0.5f;

                const auto baseIndex = static_cast<uint32_t>(vertices.size() / 10);
                for (int vi = 0; vi < 4; ++vi) {
                    const bool hiU = fi.flipU ? (vi == 0 || vi == 3) : (vi == 1 || vi == 2);
                    const bool hiV = fi.flipV ? (vi == 0 || vi == 1) : (vi == 2 || vi == 3);
                    glm::vec3 pos{};
                    pos[N] = dFace;
                    pos[U] = hiU ? uHigh : uLow;
                    pos[V] = hiV ? vHigh : vLow;
                    vertices.push_back(pos.x);
                    vertices.push_back(pos.y);
                    vertices.push_back(pos.z);
                    vertices.push_back(uvs[vi][0]);
                    vertices.push_back(uvs[vi][1]);
                    vertices.push_back(tileU0);
                    vertices.push_back(tileV0);
                    glm::vec3 normal(0.0f);
                    normal[N] = static_cast<float>(fi.normalDir);
                    vertices.push_back(normal.x);
                    vertices.push_back(normal.y);
                    vertices.push_back(normal.z);
                }

                auto& destination = cell.renderPass == 2 ? material.transparent :
                                    (cell.renderPass == 1 ? material.cutout : material.opaque);
                destination.insert(destination.end(), {baseIndex, baseIndex + 1, baseIndex + 2,
                                                       baseIndex + 2, baseIndex + 3, baseIndex});
                if (cell.renderPass == 2) {
                    glm::vec3 center{};
                    center[N] = dFace;
                    center[U] = (uLow + uHigh) * 0.5f;
                    center[V] = (vLow + vHigh) * 0.5f;
                    glm::vec3 normal(0.0f);
                    normal[N] = static_cast<float>(fi.normalDir);
                    transparentFaces_.push_back({center + glm::vec3(chunkOrigin), normal,
                                                 material.transparent.size() - 6, 6, cell.material});
                }
            }}
        }
    }

    const auto appendQuad = [&](const glm::vec3& a, const glm::vec3& b,
                                const glm::vec3& c, const glm::vec3& d,
                                const float u0, const float v0,
                                const float u1, const float v1, bool blended, float height,
                                size_t materialIndex) {
        const glm::vec3 ab = b - a;
        const glm::vec3 ac = c - a;
        glm::vec3 normal = glm::normalize(glm::cross(ab, ac));
        if (glm::dot(normal, a) < 0.0f) normal = -normal;

        const uint32_t baseIndex = static_cast<uint32_t>(vertices.size() / 10);
        const glm::vec3 corners[4] = {a, b, c, d};
        const float clippedV = v1 - (v1 - v0) * height;
        const float uvs[4][2] = {{u0, v1}, {u1, v1}, {u1, clippedV}, {u0, clippedV}};
        for (int vi = 0; vi < 4; ++vi) {
            vertices.push_back(corners[vi].x);
            vertices.push_back(corners[vi].y);
            vertices.push_back(corners[vi].z);
            vertices.push_back(uvs[vi][0]);
            vertices.push_back(uvs[vi][1]);
            vertices.push_back(u0);
            vertices.push_back(v0);
            vertices.push_back(normal.x);
            vertices.push_back(normal.y);
            vertices.push_back(normal.z);
        }
        auto& material = groups[materialIndex];
        auto& destination = blended ? material.transparent : material.cutout;
        destination.insert(destination.end(), {baseIndex, baseIndex + 1, baseIndex + 2,
                                               baseIndex + 2, baseIndex + 3, baseIndex});
        if (blended) transparentFaces_.push_back({(a + b + c + d) * 0.25f + glm::vec3(chunkOrigin),
                                                  normal, material.transparent.size() - 6, 6, materialIndex});
    };

    const auto appendBillboard = [&](const glm::vec3& center, const float u0, const float v0,
                                     const float u1, const float v1, bool blended, float height,
                                     size_t materialIndex) {
        const uint32_t baseIndex = static_cast<uint32_t>(vertices.size() / 10);
        constexpr float kHalfWidth = 0.45f;
        const float kHalfHeight = 0.5f * height;
        const float offsets[4][2] = {
            {-kHalfWidth, -kHalfHeight}, {kHalfWidth, -kHalfHeight},
            {kHalfWidth, kHalfHeight}, {-kHalfWidth, kHalfHeight}
        };
        const float clippedV = v1 - (v1 - v0) * height;
        const float uvs[4][2] = {{u0, v1}, {u1, v1}, {u1, clippedV}, {u0, clippedV}};
        for (int i = 0; i < 4; ++i) {
            vertices.insert(vertices.end(), {center.x, center.y, center.z,
                uvs[i][0], uvs[i][1], u0, v0, offsets[i][0], offsets[i][1], 2.0f});
        }
        auto& material = groups[materialIndex];
        auto& destination = blended ? material.transparent : material.cutout;
        destination.insert(destination.end(), {baseIndex, baseIndex + 1, baseIndex + 2,
                                               baseIndex + 2, baseIndex + 3, baseIndex});
        if (blended)
            transparentFaces_.push_back({center + glm::vec3(chunkOrigin), glm::vec3(0.0f, 0.0f, 1.0f),
                                         material.transparent.size() - 6, 6, materialIndex});
    };

    for (int lx = 0; lx < kSize; ++lx)
    for (int ly = 0; ly < kSize; ++ly)
    for (int lz = 0; lz < kSize; ++lz) {
        const CellData& cell = blocks_[lx][ly][lz];
        if (!cell.exists) continue;
        const BlockData* blockData = registry.Get(cell.blockID);
        if (!blockData || blockData->model != BlockModel::Custom ||
            blockData->customModelVertices.empty()) continue;

        const size_t materialIndex = materialFor(*blockData);
        auto& material = groups[materialIndex];
        const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width()));
        const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height()));
        const FaceTile& tile = blockData->faceTiles[4];
        const float tileU = static_cast<float>(tile.x) * tileW;
        const float tileV = static_cast<float>(tile.y) * tileH;
        const bool blended = material.nativeUV ? material.atlas->HasPartialAlpha() :
                             material.atlas->TileHasPartialAlpha(tile.x, tile.y);
        auto& destination = blended ? material.transparent : material.cutout;
        const glm::vec3 center(lx, ly, lz);
        const auto* posed = animationAtWorld ? animationAtWorld(chunkOrigin + glm::ivec3(lx, ly, lz)) : nullptr;
        const auto& modelVertices = posed ? *posed : blockData->customModelVertices;
        for (size_t i = 0; i < modelVertices.size(); i += 3) {
            const uint32_t baseIndex = static_cast<uint32_t>(vertices.size() / 10);
            glm::vec3 faceCenter(0.0f);
            for (size_t corner = 0; corner < 3; ++corner) {
                const BlockModelVertex& vertex = modelVertices[i + corner];
                glm::vec3 local = vertex.position;
                const float height = blockData->layers.Height(cell.layers);
                local.y = (local.y + 0.5f) * height - 0.5f;
                const glm::vec3 position = center + local;
                const glm::vec3 normal = glm::normalize(glm::vec3(vertex.normal.x,
                                                                  vertex.normal.y / height,
                                                                  vertex.normal.z));
                const float u = material.nativeUV ? std::clamp(vertex.uv.x, 0.0f, 1.0f) :
                    tileU + std::clamp(vertex.uv.x, 0.0f, 1.0f) * tileW;
                const float v = material.nativeUV ? std::clamp(vertex.uv.y, 0.0f, 1.0f) :
                    tileV + std::clamp(vertex.uv.y, 0.0f, 1.0f) * tileH;
                vertices.insert(vertices.end(), {position.x, position.y, position.z,
                    u, v, material.nativeUV ? 0.0f : tileU, material.nativeUV ? 0.0f : tileV,
                    normal.x, normal.y, normal.z});
                faceCenter += position;
            }
            destination.insert(destination.end(), {baseIndex, baseIndex + 1, baseIndex + 2});
            if (blended) {
                faceCenter = faceCenter / 3.0f + glm::vec3(chunkOrigin);
                const BlockModelVertex& first = modelVertices[i];
                transparentFaces_.push_back({faceCenter, first.normal, material.transparent.size() - 3, 3, materialIndex});
            }
        }
    }

    for (int lx = 0; lx < kSize; ++lx)
    for (int ly = 0; ly < kSize; ++ly)
    for (int lz = 0; lz < kSize; ++lz) {
        const CellData& cell = blocks_[lx][ly][lz];
        if (!cell.exists) continue;
        const BlockData* blockData = registry.Get(cell.blockID);
        if (!blockData || !blockData->layers.enabled ||
            (blockData->model != BlockModel::Cube &&
             (blockData->model != BlockModel::Custom || !blockData->customModelVertices.empty()))) continue;

        const size_t materialIndex = materialFor(*blockData);
        auto& material = groups[materialIndex];
        const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width()));
        const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height()));
        const uint8_t layerCount = cell.layers == 0
            ? blockData->layers.defaultLayers
            : std::clamp(cell.layers, blockData->layers.minLayers, blockData->layers.maxLayers);
        const float height = blockData->layers.Height(layerCount);
        if (height >= 1.0f) continue;
        const glm::vec3 center(lx, ly, lz);
        for (int f = 0; f < 6; ++f) {
            const FaceInfo& fi = kFaceInfo[f];
            glm::ivec3 offset(0);
            offset[fi.normalAxis] = fi.normalDir;
            const auto neighbor = neighborAt(glm::ivec3(lx, ly, lz) + offset);
            float lower = 0.0f;
            const BlockData* other = neighbor ? registry.Get(neighbor->blockID) : nullptr;
            if (neighbor && blocksFace(*blockData, other)) {
                const float otherHeight = other ? heightOf(*other, neighbor->layers) : 1.0f;
                if (f == 5 && otherHeight >= 1.0f) continue;
                if (f != 4 && f != 5) lower = otherHeight;
            }
            if (lower >= height) continue;

            const uint8_t rot = cell.rotation;
            const int srcFace = rot < 6 ? kFaceRemap[rot][f] : f;
            const FaceTile& tile = blockData->faceTiles[static_cast<size_t>(srcFace)];
            const float tileU = tile.x * tileW;
            const float tileV = tile.y * tileH;
            const float lowU = center[fi.uAxis] - 0.5f;
            const float highU = center[fi.uAxis] + 0.5f;
            const float lowV = center[fi.vAxis] - 0.5f + (fi.vAxis == 1 ? lower : 0.0f);
            const float highV = center[fi.vAxis] - 0.5f + (fi.vAxis == 1 ? height : 1.0f);
            const float facePos = center[fi.normalAxis] +
                (f == 4 ? height - 0.5f : fi.normalDir * 0.5f);
            const uint32_t base = static_cast<uint32_t>(vertices.size() / 10);
            for (int vi = 0; vi < 4; ++vi) {
                const bool hiU = fi.flipU ? (vi == 0 || vi == 3) : (vi == 1 || vi == 2);
                const bool hiV = fi.flipV ? (vi == 0 || vi == 1) : (vi == 2 || vi == 3);
                glm::vec3 p{};
                p[fi.normalAxis] = facePos;
                p[fi.uAxis] = hiU ? highU : lowU;
                p[fi.vAxis] = hiV ? highV : lowV;
                glm::vec3 normal(0.0f);
                normal[fi.normalAxis] = static_cast<float>(fi.normalDir);
                const float uvU = tileU + ((vi == 1 || vi == 2) ? tileW : 0.0f);
                const float uvV = fi.vAxis == 1
                    ? tileV + (1.0f - (hiV ? height : lower)) * tileH
                    : tileV + ((vi == 0 || vi == 1) ? tileH : 0.0f);
                vertices.insert(vertices.end(), {p.x, p.y, p.z, uvU, uvV, tileU, tileV,
                                                  normal.x, normal.y, normal.z});
            }
            const bool blended = material.atlas->TileHasPartialAlpha(tile.x, tile.y);
            auto& destination = blended ? material.transparent :
                                (seeThrough(*blockData) ? material.cutout : material.opaque);
            destination.insert(destination.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
            if (blended) {
                glm::vec3 faceCenter = center;
                faceCenter[fi.normalAxis] = facePos;
                faceCenter[fi.vAxis] = (lowV + highV) * 0.5f;
                glm::vec3 normal(0.0f);
                normal[fi.normalAxis] = static_cast<float>(fi.normalDir);
                transparentFaces_.push_back({faceCenter + glm::vec3(chunkOrigin), normal,
                                             material.transparent.size() - 6, 6, materialIndex});
            }
        }
    }

    for (int lx = 0; lx < kSize; ++lx)
    for (int ly = 0; ly < kSize; ++ly)
    for (int lz = 0; lz < kSize; ++lz) {
        const CellData& cell = blocks_[lx][ly][lz];
        if (!cell.exists) continue;
        const BlockData* blockData = registry.Get(cell.blockID);
        if (!blockData || blockData->model == BlockModel::Cube ||
            blockData->model == BlockModel::Custom) continue;

        const size_t materialIndex = materialFor(*blockData);
        auto& material = groups[materialIndex];
        const float tileW = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width()));
        const float tileH = float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height()));
        const glm::vec3 center(lx, ly, lz);
        const float u0 = static_cast<float>(blockData->faceTiles[4].x) * tileW;
        const float v0 = static_cast<float>(blockData->faceTiles[4].y) * tileH;
        const float u1 = u0 + tileW;
        const float v1 = v0 + tileH;
        const bool blended = material.atlas->TileHasPartialAlpha(blockData->faceTiles[4].x, blockData->faceTiles[4].y);
        const float height = blockData->layers.Height(cell.layers);
        const float top = height - 0.5f;

        if (blockData->model == BlockModel::HashPlane) {
            appendQuad(center + glm::vec3(-0.45f, -0.5f, -0.45f),
                       center + glm::vec3(-0.45f, -0.5f,  0.45f),
                       center + glm::vec3(-0.45f,  top,  0.45f),
                       center + glm::vec3(-0.45f,  top, -0.45f),
                       u0, v0, u1, v1, blended, height, materialIndex);
            appendQuad(center + glm::vec3(-0.45f, -0.5f, -0.45f),
                       center + glm::vec3( 0.45f, -0.5f, -0.45f),
                       center + glm::vec3( 0.45f,  top, -0.45f),
                       center + glm::vec3(-0.45f,  top, -0.45f),
                       u0, v0, u1, v1, blended, height, materialIndex);
        } else if (blockData->model == BlockModel::Billboard) {
            appendBillboard(center + glm::vec3(0, (height - 1.0f) * 0.5f, 0),
                            u0, v0, u1, v1, blended, height, materialIndex);
        } else {
            appendQuad(center + glm::vec3(-0.45f, -0.5f, -0.45f),
                       center + glm::vec3( 0.45f, -0.5f,  0.45f),
                       center + glm::vec3( 0.45f,  top,  0.45f),
                       center + glm::vec3(-0.45f,  top, -0.45f),
                       u0, v0, u1, v1, blended, height, materialIndex);
            appendQuad(center + glm::vec3( 0.45f, -0.5f, -0.45f),
                       center + glm::vec3(-0.45f, -0.5f,  0.45f),
                       center + glm::vec3(-0.45f,  top,  0.45f),
                       center + glm::vec3( 0.45f,  top, -0.45f),
                       u0, v0, u1, v1, blended, height, materialIndex);
        }
    }

    std::vector<uint32_t> indices;
    std::vector<size_t> transparentOffsets;
    opaqueIndexCount_ = cutoutIndexCount_ = 0;
    for (const auto& group : groups) {
        const size_t opaqueOffset = indices.size();
        indices.insert(indices.end(), group.opaque.begin(), group.opaque.end());
        const size_t cutoutOffset = indices.size();
        indices.insert(indices.end(), group.cutout.begin(), group.cutout.end());
        transparentOffsets.push_back(indices.size());
        indices.insert(indices.end(), group.transparent.begin(), group.transparent.end());
        materials_.push_back({group.owned, group.atlas, group.maps, group.nativeUV, group.cullLights, opaqueOffset,
            static_cast<GLsizei>(group.opaque.size()), cutoutOffset, static_cast<GLsizei>(group.cutout.size())});
        opaqueIndexCount_ += static_cast<int>(group.opaque.size());
        cutoutIndexCount_ += static_cast<int>(group.cutout.size());
    }
    for (auto& face : transparentFaces_) face.indexOffset += transparentOffsets[face.material];
    if (!vertices.empty()) {
        meshMin_ = meshMax_ = glm::vec3(vertices[0], vertices[1], vertices[2]);
        for (size_t i = 10; i < vertices.size(); i += 10) {
            const glm::vec3 position(vertices[i], vertices[i + 1], vertices[i + 2]);
            meshMin_ = glm::min(meshMin_, position);
            meshMax_ = glm::max(meshMax_, position);
        }
    }
    if (!EnsureGPUResources()) return false;

    cglBindVertexArray(vao_);

    cglBindBuffer(GL_ARRAY_BUFFER, vbo_);
    cglBufferData(GL_ARRAY_BUFFER,
                  static_cast<GLsizeiptr>(vertices.size() * sizeof(float)),
                  vertices.empty() ? nullptr : vertices.data(),
                  GL_DYNAMIC_DRAW);

    cglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    cglBufferData(GL_ELEMENT_ARRAY_BUFFER,
                  static_cast<GLsizeiptr>(indices.size() * sizeof(uint32_t)),
                  indices.empty() ? nullptr : indices.data(),
                  GL_DYNAMIC_DRAW);

    indexCount_ = static_cast<int>(indices.size());
    cglBindVertexArray(0);

    dirty_ = false;
    return true;
}

void Chunk::DrawOpaque(Shader& shader, int lightOffset, int lightCount, bool bindMaterials) const {
    if (vao_ == 0 || opaqueIndexCount_ == 0) return;
    cglBindVertexArray(vao_);
    for (const auto& material : materials_) {
        if (!material.opaqueCount) continue;
        const bool cullLights = material.cullLights && lightOffset >= 0;
        shader.SetInt("uUseChunkLightList", cullLights ? 1 : 0);
        if (cullLights) {
            shader.SetInt("uChunkLightOffset", lightOffset);
            shader.SetInt("uChunkLightCount", lightCount);
        }
        material.atlas->Bind(GL_TEXTURE0);
        if (bindMaterials) {
            if (material.maps) material.maps->Bind(shader, *material.atlas);
            else MaterialTextures::Disable(shader);
        }
        shader.SetInt("uNativeUV", material.nativeUV ? 1 : 0);
        shader.SetVec2("uTileSize",
            material.nativeUV ? 1.0f : float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width())),
            material.nativeUV ? 1.0f : float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height())));
        glDrawElements(GL_TRIANGLES, material.opaqueCount, GL_UNSIGNED_INT,
                       reinterpret_cast<void*>(material.opaqueOffset * sizeof(uint32_t)));
    }
}

void Chunk::DrawCutout(Shader& shader, int lightOffset, int lightCount, bool bindMaterials) const {
    if (vao_ == 0 || cutoutIndexCount_ == 0) return;
    cglBindVertexArray(vao_);
    for (const auto& material : materials_) {
        if (!material.cutoutCount) continue;
        const bool cullLights = material.cullLights && lightOffset >= 0;
        shader.SetInt("uUseChunkLightList", cullLights ? 1 : 0);
        if (cullLights) {
            shader.SetInt("uChunkLightOffset", lightOffset);
            shader.SetInt("uChunkLightCount", lightCount);
        }
        material.atlas->Bind(GL_TEXTURE0);
        if (bindMaterials) {
            if (material.maps) material.maps->Bind(shader, *material.atlas);
            else MaterialTextures::Disable(shader);
        }
        shader.SetInt("uNativeUV", material.nativeUV ? 1 : 0);
        shader.SetVec2("uTileSize",
            material.nativeUV ? 1.0f : float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Width())),
            material.nativeUV ? 1.0f : float(MeshConstants::kTilePixelSize) / float(std::max(1, material.atlas->Height())));
        glDrawElements(GL_TRIANGLES, material.cutoutCount, GL_UNSIGNED_INT,
                       reinterpret_cast<void*>(material.cutoutOffset * sizeof(uint32_t)));
    }
}

void Chunk::QueueTransparentFaces(TransparentRenderQueue& queue, Shader& shader, glm::ivec3 origin,
                                  int lightOffset, int lightCount) const {
    if (vao_ == 0) return;
    for (const TransparentFace& face : transparentFaces_)
        queue.Add(face.center, face.normal, origin, vao_, face.indexOffset,
                  face.indexCount, shader, materials_[face.material].atlas,
                  materials_[face.material].nativeUV,
                  materials_[face.material].cullLights ? lightOffset : -1, lightCount,
                  materials_[face.material].maps.get());
}

void Chunk::DrawShadow(Shader& shader) const {
    DrawOpaque(shader, -1, 0, false);
    DrawCutout(shader, -1, 0, false);
}

void Chunk::DrawWireframe() const {
    if (vao_ == 0 || indexCount_ == 0) return;
    cglBindVertexArray(vao_);
    glDrawElements(GL_TRIANGLES, indexCount_, GL_UNSIGNED_INT, reinterpret_cast<void*>(0));
}
