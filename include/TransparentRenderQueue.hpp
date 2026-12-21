#pragma once

#include <cstddef>
#include <vector>

#include <glm/glm.hpp>
#include <SDL3/SDL_opengl.h>

class AtlasTexture;
class Shader;

class TransparentRenderQueue {
public:
    void Add(glm::vec3 center, glm::vec3 normal, glm::ivec3 origin, GLuint vao,
             size_t indexOffset, Shader& shader);
    bool Draw(const AtlasTexture& atlas, const glm::mat4& projection, const glm::mat4& view);

private:
    struct Face {
        glm::vec3 center;
        glm::vec3 normal;
        glm::ivec3 origin;
        GLuint vao;
        size_t indexOffset;
        Shader* shader;
        float depth = 0.0f;
        float facing = 0.0f;
    };
    std::vector<Face> faces_;
};
