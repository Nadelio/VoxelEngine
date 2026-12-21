#include "TransparentRenderQueue.hpp"

#include <algorithm>

#include <SDL3/SDL.h>
#include <glm/gtc/matrix_transform.hpp>
#include <glm/gtc/type_ptr.hpp>

#include "AtlasTexture.hpp"
#include "Shader.hpp"

void TransparentRenderQueue::Add(glm::vec3 center, glm::vec3 normal, glm::ivec3 origin, GLuint vao,
                                 size_t indexOffset, Shader& shader) {
    faces_.push_back({center, normal, origin, vao, indexOffset, &shader});
}

bool TransparentRenderQueue::Draw(const AtlasTexture& atlas, const glm::mat4& projection,
                                  const glm::mat4& view) {
    if (faces_.empty()) return true;
    static const auto bindVertexArray = reinterpret_cast<PFNGLBINDVERTEXARRAYPROC>(
        SDL_GL_GetProcAddress("glBindVertexArray"));
    static const auto multiDrawElements = reinterpret_cast<PFNGLMULTIDRAWELEMENTSPROC>(
        SDL_GL_GetProcAddress("glMultiDrawElements"));
    static const auto blendFuncSeparate = reinterpret_cast<PFNGLBLENDFUNCSEPARATEPROC>(
        SDL_GL_GetProcAddress("glBlendFuncSeparate"));
    if (!bindVertexArray || !multiDrawElements || !blendFuncSeparate) {
        SDL_Log("Could not load OpenGL functions for transparent rendering");
        return false;
    }

    for (Face& face : faces_) {
        face.depth = -(view * glm::vec4(face.center, 1.0f)).z;
        face.facing = -(view * glm::vec4(face.normal, 0.0f)).z;
    }
    std::sort(faces_.begin(), faces_.end(), [](const Face& a, const Face& b) {
        if (a.depth != b.depth) return a.depth > b.depth;
        // At a shared boundary, draw the far volume's front before the near volume's back.
        if (a.facing != b.facing) return a.facing < b.facing;
        if (a.center.x != b.center.x) return a.center.x < b.center.x;
        if (a.center.y != b.center.y) return a.center.y < b.center.y;
        if (a.center.z != b.center.z) return a.center.z < b.center.z;
        if (a.vao != b.vao) return a.vao < b.vao;
        return a.indexOffset < b.indexOffset;
    });

    const GLboolean blendEnabled = glIsEnabled(GL_BLEND);
    const GLboolean cullEnabled = glIsEnabled(GL_CULL_FACE);
    GLboolean depthMask;
    GLint srcRgb, dstRgb, srcAlpha, dstAlpha, depthFunc;
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    glGetIntegerv(GL_BLEND_SRC_RGB, &srcRgb);
    glGetIntegerv(GL_BLEND_DST_RGB, &dstRgb);
    glGetIntegerv(GL_BLEND_SRC_ALPHA, &srcAlpha);
    glGetIntegerv(GL_BLEND_DST_ALPHA, &dstAlpha);
    glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glDepthMask(GL_FALSE);
    if (depthFunc == GL_LESS) glDepthFunc(GL_LEQUAL);
    glDisable(GL_CULL_FACE);
    atlas.Bind(GL_TEXTURE0);

    std::vector<GLsizei> counts;
    std::vector<const void*> offsets;
    for (size_t first = 0; first < faces_.size();) {
        const Face& current = faces_[first];
        size_t end = first + 1;
        while (end < faces_.size() && faces_[end].vao == current.vao &&
               faces_[end].shader == current.shader && faces_[end].origin == current.origin)
            ++end;
        counts.assign(end - first, 6);
        offsets.clear();
        offsets.reserve(end - first);
        for (size_t i = first; i < end; ++i)
            offsets.push_back(reinterpret_cast<const void*>(faces_[i].indexOffset * sizeof(uint32_t)));
        current.shader->Use();
        const glm::mat4 model = glm::translate(glm::mat4(1.0f), glm::vec3(current.origin));
        current.shader->SetMat4("uModel", glm::value_ptr(model));
        current.shader->SetMat4("uMVP", glm::value_ptr(projection * view * model));
        bindVertexArray(current.vao);
        multiDrawElements(GL_TRIANGLES, counts.data(), GL_UNSIGNED_INT, offsets.data(),
                          static_cast<GLsizei>(counts.size()));
        first = end;
    }
    bindVertexArray(0);
    glDepthMask(depthMask);
    if (depthFunc == GL_LESS) glDepthFunc(GL_LESS);
    blendFuncSeparate(static_cast<GLenum>(srcRgb), static_cast<GLenum>(dstRgb),
                      static_cast<GLenum>(srcAlpha), static_cast<GLenum>(dstAlpha));
    if (!blendEnabled) glDisable(GL_BLEND);
    if (cullEnabled) glEnable(GL_CULL_FACE);
    faces_.clear();
    return true;
}
