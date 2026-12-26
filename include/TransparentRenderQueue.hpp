#pragma once

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>
#include <SDL3/SDL_opengl.h>

class AtlasTexture;
class Shader;
struct MaterialTextures;

class TransparentRenderQueue {
public:
    void Add(glm::vec3 center, glm::vec3 normal, glm::ivec3 origin, GLuint vao,
             size_t indexOffset, GLsizei indexCount, Shader& shader,
             const AtlasTexture* atlas = nullptr, bool nativeUV = false,
             int lightOffset = -1, int lightCount = 0, const MaterialTextures* maps = nullptr);
    bool Draw(const AtlasTexture& atlas, const glm::mat4& projection, const glm::mat4& view);

private:
    struct Face {
        glm::vec3 center;
        glm::vec3 normal;
        glm::ivec3 origin;
        GLuint vao;
        size_t indexOffset;
        GLsizei indexCount;
        Shader* shader;
        const AtlasTexture* atlas;
        bool nativeUV;
        int lightOffset;
        int lightCount;
        const MaterialTextures* maps;
        float depth = 0.0f;
        float facing = 0.0f;
    };
    std::vector<Face> faces_;
};
