#include "CubeMesh.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <SDL3/SDL.h>

#include "BlockRegistry.hpp"
#include "MeshConstants.hpp"

namespace {
    PFNGLGENVERTEXARRAYSPROC pglGenVertexArrays = nullptr;
    PFNGLBINDVERTEXARRAYPROC pglBindVertexArray = nullptr;
    PFNGLGENBUFFERSPROC pglGenBuffers = nullptr;
    PFNGLBINDBUFFERPROC pglBindBuffer = nullptr;
    PFNGLBUFFERDATAPROC pglBufferData = nullptr;
    PFNGLVERTEXATTRIBPOINTERPROC pglVertexAttribPointer = nullptr;
    PFNGLENABLEVERTEXATTRIBARRAYPROC pglEnableVertexAttribArray = nullptr;
    PFNGLDELETEVERTEXARRAYSPROC pglDeleteVertexArrays = nullptr;
    PFNGLDELETEBUFFERSPROC pglDeleteBuffers = nullptr;
}

CubeMesh::~CubeMesh() {
    if (ebo_ != 0 && pglDeleteBuffers) {
        pglDeleteBuffers(1, &ebo_);
    }
    if (vbo_ != 0 && pglDeleteBuffers) {
        pglDeleteBuffers(1, &vbo_);
    }
    if (vao_ != 0 && pglDeleteVertexArrays) {
        pglDeleteVertexArrays(1, &vao_);
    }
}

bool CubeMesh::LoadMeshGLFunctions() {
    pglGenVertexArrays = reinterpret_cast<PFNGLGENVERTEXARRAYSPROC>(SDL_GL_GetProcAddress("glGenVertexArrays"));
    pglBindVertexArray = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>(SDL_GL_GetProcAddress("glBindVertexArray"));
    pglGenBuffers = reinterpret_cast<PFNGLGENBUFFERSPROC>(SDL_GL_GetProcAddress("glGenBuffers"));
    pglBindBuffer = reinterpret_cast<PFNGLBINDBUFFERPROC>(SDL_GL_GetProcAddress("glBindBuffer"));
    pglBufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(SDL_GL_GetProcAddress("glBufferData"));
    pglVertexAttribPointer = reinterpret_cast<PFNGLVERTEXATTRIBPOINTERPROC>(SDL_GL_GetProcAddress("glVertexAttribPointer"));
    pglEnableVertexAttribArray = reinterpret_cast<PFNGLENABLEVERTEXATTRIBARRAYPROC>(SDL_GL_GetProcAddress("glEnableVertexAttribArray"));
    pglDeleteVertexArrays = reinterpret_cast<PFNGLDELETEVERTEXARRAYSPROC>(SDL_GL_GetProcAddress("glDeleteVertexArrays"));
    pglDeleteBuffers = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteBuffers"));

    return pglGenVertexArrays && pglBindVertexArray && pglGenBuffers && pglBindBuffer &&
           pglBufferData && pglVertexAttribPointer && pglEnableVertexAttribArray &&
           pglDeleteVertexArrays && pglDeleteBuffers;
}

bool CubeMesh::Initialize() {
    if (!LoadMeshGLFunctions()) {
        SDL_Log("CubeMesh: failed to load required OpenGL functions.");
        return false;
    }

    vertices_.assign(MeshConstants::cube_mesh.begin(), MeshConstants::cube_mesh.end());
    indices_.assign(MeshConstants::kCubeIndices.begin(), MeshConstants::kCubeIndices.end());
    for (std::size_t face = 0; face < faceIndexOffsets_.size(); ++face)
        faceIndexOffsets_[face] = face * 6;
    cubeGeometry_ = true;

    pglGenVertexArrays(1, &vao_);
    pglGenBuffers(1, &vbo_);
    pglGenBuffers(1, &ebo_);

    pglBindVertexArray(vao_);

    pglBindBuffer(GL_ARRAY_BUFFER, vbo_);
    pglBufferData(
        GL_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(vertices_.size() * sizeof(float)),
        vertices_.data(),
        GL_DYNAMIC_DRAW
    );

    pglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    pglBufferData(
        GL_ELEMENT_ARRAY_BUFFER,
        static_cast<GLsizeiptr>(indices_.size() * sizeof(std::uint32_t)),
        indices_.data(),
        GL_DYNAMIC_DRAW
    );

    pglVertexAttribPointer(0, 3, GL_FLOAT, GL_FALSE, 5 * static_cast<GLsizei>(sizeof(float)), reinterpret_cast<void*>(0));
    pglEnableVertexAttribArray(0);
    pglVertexAttribPointer(
        1,
        2,
        GL_FLOAT,
        GL_FALSE,
        5 * static_cast<GLsizei>(sizeof(float)),
        reinterpret_cast<void*>(3 * sizeof(float))
    );
    pglEnableVertexAttribArray(1);

    pglBindVertexArray(0);
    return true;
}

void CubeMesh::SetFaceTiles(const AtlasTexture& atlas, const FaceTileMap& faceTiles) {
    vertices_.assign(MeshConstants::cube_mesh.begin(), MeshConstants::cube_mesh.end());
    indices_.assign(MeshConstants::kCubeIndices.begin(), MeshConstants::kCubeIndices.end());
    for (int face = 0; face < 6; ++face) {
        const std::array<float, 8> tileUV = atlas.TileUV32(faceTiles[face].x, faceTiles[face].y);
        for (int localVertex = 0; localVertex < 4; ++localVertex) {
            const int vertexIndex = face * 4 + localVertex;
            const int base = vertexIndex * 5;
            vertices_[static_cast<std::size_t>(base + 3)] = tileUV[localVertex * 2 + 0];
            vertices_[static_cast<std::size_t>(base + 4)] = tileUV[localVertex * 2 + 1];
        }
        faceIndexOffsets_[static_cast<std::size_t>(face)] = static_cast<std::size_t>(face) * 6;
    }
    cubeGeometry_ = true;
    UploadMesh();
}

bool CubeMesh::SetBlockModel(const BlockData& block, const AtlasTexture& atlas,
                             const std::vector<BlockModelVertex>* pose) {
    std::vector<float> vertices;
    std::vector<std::uint32_t> indices;
    std::array<std::size_t, 6> faceOffsets{};
    bool isCube = false;

    const auto appendVertex = [&](const glm::vec3& position, float u, float v) {
        vertices.insert(vertices.end(), {position.x, position.y, position.z, u, v});
    };
    const auto appendQuad = [&](const glm::vec3& a, const glm::vec3& b,
                                const glm::vec3& c, const glm::vec3& d,
                                const std::array<float, 8>& uv) {
        const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 5);
        appendVertex(a, uv[0], uv[1]);
        appendVertex(b, uv[2], uv[3]);
        appendVertex(c, uv[4], uv[5]);
        appendVertex(d, uv[6], uv[7]);
        indices.insert(indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
    };

    if (block.model == BlockModel::Cube) {
        isCube = true;
        for (int face = 0; face < 6; ++face) {
            faceOffsets[static_cast<std::size_t>(face)] = indices.size();
            const auto& uv = atlas.TileUV32(block.faceTiles[static_cast<std::size_t>(face)].x,
                                            block.faceTiles[static_cast<std::size_t>(face)].y);
            const std::uint32_t base = static_cast<std::uint32_t>(vertices.size() / 5);
            for (int corner = 0; corner < 4; ++corner) {
                const std::size_t source = static_cast<std::size_t>(face * 4 + corner) * 5;
                appendVertex(glm::vec3(MeshConstants::cube_mesh[source],
                                      MeshConstants::cube_mesh[source + 1],
                                      MeshConstants::cube_mesh[source + 2]),
                             uv[static_cast<std::size_t>(corner * 2)],
                             uv[static_cast<std::size_t>(corner * 2 + 1)]);
            }
            indices.insert(indices.end(), {base, base + 1, base + 2, base + 2, base + 3, base});
        }
    } else {
        const FaceTile& tile = block.faceTiles[static_cast<std::size_t>(CubeFace::Top)];
        const std::array<float, 8> uv = atlas.TileUV32(tile.x, tile.y);
        switch (block.model) {
            case BlockModel::XPlane:
                appendQuad({-0.45f, -0.5f, -0.45f}, {0.45f, -0.5f, 0.45f},
                           {0.45f, 0.5f, 0.45f}, {-0.45f, 0.5f, -0.45f}, uv);
                appendQuad({0.45f, -0.5f, -0.45f}, {-0.45f, -0.5f, 0.45f},
                           {-0.45f, 0.5f, 0.45f}, {0.45f, 0.5f, -0.45f}, uv);
                break;
            case BlockModel::HashPlane:
                appendQuad({-0.45f, -0.5f, -0.45f}, {-0.45f, -0.5f, 0.45f},
                           {-0.45f, 0.5f, 0.45f}, {-0.45f, 0.5f, -0.45f}, uv);
                appendQuad({-0.45f, -0.5f, -0.45f}, {0.45f, -0.5f, -0.45f},
                           {0.45f, 0.5f, -0.45f}, {-0.45f, 0.5f, -0.45f}, uv);
                break;
            case BlockModel::Billboard:
                appendQuad({-0.45f, -0.5f, 0.0f}, {0.45f, -0.5f, 0.0f},
                           {0.45f, 0.5f, 0.0f}, {-0.45f, 0.5f, 0.0f}, uv);
                break;
            case BlockModel::Custom:
                if ((pose ? *pose : block.customModelVertices).empty() ||
                    (pose ? *pose : block.customModelVertices).size() % 3 != 0)
                    return false;
                for (const BlockModelVertex& vertex : (pose ? *pose : block.customModelVertices)) {
                    const float u = block.customAtlas
                        ? std::clamp(vertex.uv.x, 0.0f, 1.0f)
                        : uv[0] + std::clamp(vertex.uv.x, 0.0f, 1.0f) * (uv[2] - uv[0]);
                    const float v = block.customAtlas
                        ? std::clamp(vertex.uv.y, 0.0f, 1.0f)
                        : uv[1] + std::clamp(vertex.uv.y, 0.0f, 1.0f) * (uv[5] - uv[1]);
                    appendVertex(vertex.position, u, v);
                    indices.push_back(static_cast<std::uint32_t>(indices.size()));
                }
                break;
            case BlockModel::Cube:
                break;
        }
    }

    if (indices.empty()) return false;
    vertices_ = std::move(vertices);
    indices_ = std::move(indices);
    faceIndexOffsets_ = faceOffsets;
    cubeGeometry_ = isCube;
    visibleFaces_ = 0x3Fu;
    UploadMesh();
    return true;
}

void CubeMesh::UploadMesh() {
    if (vao_ == 0) return;
    pglBindVertexArray(vao_);
    pglBindBuffer(GL_ARRAY_BUFFER, vbo_);
    pglBufferData(GL_ARRAY_BUFFER, static_cast<GLsizeiptr>(vertices_.size() * sizeof(float)),
                  vertices_.empty() ? nullptr : vertices_.data(), GL_DYNAMIC_DRAW);
    pglBindBuffer(GL_ELEMENT_ARRAY_BUFFER, ebo_);
    pglBufferData(GL_ELEMENT_ARRAY_BUFFER,
                  static_cast<GLsizeiptr>(indices_.size() * sizeof(std::uint32_t)),
                  indices_.empty() ? nullptr : indices_.data(), GL_DYNAMIC_DRAW);
    pglBindVertexArray(0);
}

void CubeMesh::SetVisibleFaces(uint8_t faceMask) {
    visibleFaces_ = faceMask;
}

void CubeMesh::Draw() const {
    pglBindVertexArray(vao_);
    if (cubeGeometry_) {
        for (int face = 0; face < 6; ++face) {
            if (visibleFaces_ & (1u << face)) {
                glDrawElements(GL_TRIANGLES, 6, GL_UNSIGNED_INT,
                    reinterpret_cast<void*>(faceIndexOffsets_[static_cast<std::size_t>(face)] *
                                            sizeof(std::uint32_t)));
            }
        }
    } else if (visibleFaces_ != 0 && !indices_.empty()) {
        glDrawElements(GL_TRIANGLES, static_cast<GLsizei>(indices_.size()), GL_UNSIGNED_INT, nullptr);
    }
}
