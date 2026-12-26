#include "LightingRenderer.hpp"
#include "MaterialTextures.hpp"

#include <algorithm>
#include <limits>
#include <stdexcept>
#include <string>

#include <glm/gtc/matrix_transform.hpp>

namespace {
PFNGLGENFRAMEBUFFERSPROC genFramebuffers = nullptr;
PFNGLDELETEFRAMEBUFFERSPROC deleteFramebuffers = nullptr;
PFNGLBINDFRAMEBUFFERPROC bindFramebuffer = nullptr;
PFNGLFRAMEBUFFERTEXTURELAYERPROC framebufferTextureLayer = nullptr;
PFNGLCHECKFRAMEBUFFERSTATUSPROC checkFramebufferStatus = nullptr;
PFNGLACTIVETEXTUREPROC activeTexture = nullptr;
PFNGLTEXIMAGE3DPROC texImage3D = nullptr;
PFNGLGENBUFFERSPROC genBuffers = nullptr;
PFNGLDELETEBUFFERSPROC deleteBuffers = nullptr;
PFNGLBINDBUFFERPROC bindBuffer = nullptr;
PFNGLBUFFERDATAPROC bufferData = nullptr;
PFNGLTEXBUFFERPROC texBuffer = nullptr;

void LoadGL() {
    if (activeTexture) return;
    genFramebuffers = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
    deleteFramebuffers = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
    bindFramebuffer = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
    framebufferTextureLayer = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURELAYERPROC>(SDL_GL_GetProcAddress("glFramebufferTextureLayer"));
    checkFramebufferStatus = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
    activeTexture = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(SDL_GL_GetProcAddress("glActiveTexture"));
    texImage3D = reinterpret_cast<PFNGLTEXIMAGE3DPROC>(SDL_GL_GetProcAddress("glTexImage3D"));
    genBuffers = reinterpret_cast<PFNGLGENBUFFERSPROC>(SDL_GL_GetProcAddress("glGenBuffers"));
    deleteBuffers = reinterpret_cast<PFNGLDELETEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteBuffers"));
    bindBuffer = reinterpret_cast<PFNGLBINDBUFFERPROC>(SDL_GL_GetProcAddress("glBindBuffer"));
    bufferData = reinterpret_cast<PFNGLBUFFERDATAPROC>(SDL_GL_GetProcAddress("glBufferData"));
    texBuffer = reinterpret_cast<PFNGLTEXBUFFERPROC>(SDL_GL_GetProcAddress("glTexBuffer"));
    if (!genFramebuffers || !deleteFramebuffers || !bindFramebuffer ||
        !framebufferTextureLayer || !checkFramebufferStatus || !activeTexture ||
        !texImage3D || !genBuffers || !deleteBuffers || !bindBuffer || !bufferData || !texBuffer) {
        activeTexture = nullptr;
        throw std::runtime_error("Point-light shadow OpenGL functions unavailable.");
    }
}

void SetVec3(const Shader& shader, const char* name, const glm::vec3& value) {
    shader.SetVec3(name, value.x, value.y, value.z);
}

float ShadowRange(const PointLight& light) {
    return light.shadowRange > 0.0f ? light.shadowRange : light.range;
}

float NearPlane(const PointLight& light) {
    return std::min(0.05f, ShadowRange(light) * 0.01f);
}
}

LightingRenderer::~LightingRenderer() {
    if (shadowMaps_) glDeleteTextures(1, &shadowMaps_);
    if (dynamicShadowMaps_) glDeleteTextures(1, &dynamicShadowMaps_);
    if (lightTexture_) glDeleteTextures(1, &lightTexture_);
    if (chunkLightTexture_) glDeleteTextures(1, &chunkLightTexture_);
    if (lightBuffer_ && deleteBuffers) deleteBuffers(1, &lightBuffer_);
    if (chunkLightBuffer_ && deleteBuffers) deleteBuffers(1, &chunkLightBuffer_);
    if (framebuffer_ && deleteFramebuffers) deleteFramebuffers(1, &framebuffer_);
}

void LightingRenderer::EnsureResources(std::size_t count, bool dynamic) {
    LoadGL();
    if (count <= shadowCapacity_ && (!dynamic || count <= dynamicShadowCapacity_)) return;
    GLint maxLayers = 0;
    glGetIntegerv(GL_MAX_ARRAY_TEXTURE_LAYERS, &maxLayers);
    if (maxLayers < 6 || count > static_cast<std::size_t>(maxLayers / 6))
        throw std::runtime_error("Point-light shadow count exceeds the OpenGL cube-map array capacity.");
    if (!framebuffer_) genFramebuffers(1, &framebuffer_);
    activeTexture(GL_TEXTURE2);
    GLint maxSize = 0;
    glGetIntegerv(GL_MAX_CUBE_MAP_TEXTURE_SIZE, &maxSize);
    shadowMapSize_ = std::min(shadowMapSize_, maxSize);
    if (shadowMapSize_ <= 0) throw std::runtime_error("OpenGL reports an invalid cube-map size.");
    const auto allocate = [&](GLuint& texture, std::size_t& capacity) {
        if (count <= capacity) return;
        if (!texture) glGenTextures(1, &texture);
        glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, texture);
        texImage3D(GL_TEXTURE_CUBE_MAP_ARRAY, 0, GL_DEPTH_COMPONENT24,
            shadowMapSize_, shadowMapSize_, static_cast<GLsizei>(count * 6),
            0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
        if (glGetError() != GL_NO_ERROR) {
            capacity = 0;
            throw std::runtime_error("Failed to allocate point-light shadow cube-map array.");
        }
        capacity = count;
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_CUBE_MAP_ARRAY, GL_TEXTURE_WRAP_R, GL_CLAMP_TO_EDGE);
    };
    if (count > shadowCapacity_) {
        allocate(shadowMaps_, shadowCapacity_);
        std::fill(staticShadowReady_.begin(), staticShadowReady_.end(), false);
    }
    if (dynamic && count > dynamicShadowCapacity_) {
        allocate(dynamicShadowMaps_, dynamicShadowCapacity_);
        std::fill(dynamicShadowReady_.begin(), dynamicShadowReady_.end(), false);
    }
}

void LightingRenderer::RenderShadows(const LightingFrame& frame,
    const std::function<void(const glm::mat4&)>& drawGeometry) {
    RenderShadowPasses(frame, nullptr, nullptr, drawGeometry, nullptr, nullptr);
}

void LightingRenderer::RenderCachedShadows(const LightingFrame& frame, ShadowGeometryVersion version,
    DynamicShadowVersion dynamicVersion,
    const std::function<void(const glm::mat4&)>& drawStaticGeometry,
    const std::function<void(const glm::mat4&)>& drawDynamicGeometry,
    const std::function<bool(const PointLight&)>& dynamicMayAffect) {
    RenderShadowPasses(frame, &version, &dynamicVersion, drawStaticGeometry, &drawDynamicGeometry,
                       &dynamicMayAffect);
}

void LightingRenderer::RenderShadowPasses(const LightingFrame& frame, const ShadowGeometryVersion* version,
    const DynamicShadowVersion* dynamicVersion,
    const std::function<void(const glm::mat4&)>& drawStaticGeometry,
    const std::function<void(const glm::mat4&)>* drawDynamicGeometry,
    const std::function<bool(const PointLight&)>* dynamicMayAffect) {
    LoadGL();
    dynamicShadows_ = drawDynamicGeometry != nullptr;
    shadowReady_.assign(frame.points.size(), false);
    shadowSlots_.assign(frame.points.size(), -1);
    std::size_t shadowCount = 0;
    for (std::size_t i = 0; i < frame.points.size(); ++i)
        if (frame.points[i].light.castsShadows)
            shadowSlots_[i] = static_cast<int>(shadowCount++);
    renderedLights_.resize(shadowCount);
    staticShadowReady_.resize(shadowCount, false);
    dynamicShadowReady_.resize(shadowCount, false);
    const bool staticChanged = !version || !staticVersionValid_ || !(*version == staticVersion_);
    if (staticChanged)
        std::fill(staticShadowReady_.begin(), staticShadowReady_.end(), false);
    if (staticChanged || !dynamicVersion || !dynamicVersionValid_ || !(*dynamicVersion == dynamicVersion_))
        std::fill(dynamicShadowReady_.begin(), dynamicShadowReady_.end(), false);
    GLint viewport[4], drawFbo = 0, readFbo = 0, textureUnit = 0, cubeBinding = 0;
    GLint depthFunc = 0;
    GLboolean depthMask = GL_FALSE;
    GLdouble clearDepth = 0;
    const GLboolean depthTest = glIsEnabled(GL_DEPTH_TEST);
    const GLboolean scissorTest = glIsEnabled(GL_SCISSOR_TEST);
    glGetIntegerv(GL_DEPTH_FUNC, &depthFunc);
    glGetBooleanv(GL_DEPTH_WRITEMASK, &depthMask);
    glGetDoublev(GL_DEPTH_CLEAR_VALUE, &clearDepth);
    glGetIntegerv(GL_VIEWPORT, viewport);
    glGetIntegerv(GL_DRAW_FRAMEBUFFER_BINDING, &drawFbo);
    glGetIntegerv(GL_READ_FRAMEBUFFER_BINDING, &readFbo);
    glGetIntegerv(GL_ACTIVE_TEXTURE, &textureUnit);
    activeTexture(GL_TEXTURE2);
    glGetIntegerv(GL_TEXTURE_BINDING_CUBE_MAP_ARRAY, &cubeBinding);
    // Restore even if resource creation or caller geometry submission throws.
    struct Restore {
        GLint* viewport;
        GLint drawFbo, readFbo, textureUnit, cubeBinding;
        GLint depthFunc;
        GLboolean depthMask, depthTest, scissorTest;
        GLdouble clearDepth;
        ~Restore() {
            bindFramebuffer(GL_DRAW_FRAMEBUFFER, drawFbo);
            bindFramebuffer(GL_READ_FRAMEBUFFER, readFbo);
            glViewport(viewport[0], viewport[1], viewport[2], viewport[3]);
            activeTexture(GL_TEXTURE2);
            glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, cubeBinding);
            activeTexture(textureUnit);
            glDepthFunc(depthFunc);
            glDepthMask(depthMask);
            glClearDepth(clearDepth);
            if (depthTest) glEnable(GL_DEPTH_TEST); else glDisable(GL_DEPTH_TEST);
            if (scissorTest) glEnable(GL_SCISSOR_TEST); else glDisable(GL_SCISSOR_TEST);
        }
    } restore{viewport, drawFbo, readFbo, textureUnit, cubeBinding,
        depthFunc, depthMask, depthTest, scissorTest, clearDepth};
    glEnable(GL_DEPTH_TEST);
    glDisable(GL_SCISSOR_TEST);
    glDepthMask(GL_TRUE);
    glDepthFunc(GL_LESS);
    glClearDepth(1.0);

    const glm::vec3 directions[6] = {{1,0,0}, {-1,0,0}, {0,1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}};
    const glm::vec3 ups[6] = {{0,-1,0}, {0,-1,0}, {0,0,1}, {0,0,-1}, {0,-1,0}, {0,-1,0}};
    if (shadowCount > 0) EnsureResources(shadowCount, dynamicShadows_);
    for (std::size_t i = 0; i < frame.points.size(); ++i) {
        const PointLight& light = frame.points[i].light;
        if (!light.castsShadows) continue;
        const std::size_t slot = static_cast<std::size_t>(shadowSlots_[i]);
        bindFramebuffer(GL_FRAMEBUFFER, framebuffer_);
        glDrawBuffer(GL_NONE);
        glReadBuffer(GL_NONE);
        glViewport(0, 0, shadowMapSize_, shadowMapSize_);
        const glm::mat4 projection = glm::perspective(glm::radians(90.0f), 1.0f, NearPlane(light), ShadowRange(light));
        const auto render = [&](GLuint texture, const std::function<void(const glm::mat4&)>& drawGeometry) {
            for (int face = 0; face < 6; ++face) {
                framebufferTextureLayer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT,
                    texture, 0, static_cast<GLint>(slot * 6 + face));
                if (checkFramebufferStatus(GL_FRAMEBUFFER) != GL_FRAMEBUFFER_COMPLETE)
                    throw std::runtime_error("Point-light shadow framebuffer incomplete.");
                glClear(GL_DEPTH_BUFFER_BIT);
                drawGeometry(projection * glm::lookAt(light.position, light.position + directions[face], ups[face]));
            }
        };
        const bool lightChanged = renderedLights_[slot].id != frame.points[i].id ||
                                  renderedLights_[slot].light.position != light.position ||
                                  ShadowRange(renderedLights_[slot].light) != ShadowRange(light);
        if (!staticShadowReady_[slot] || lightChanged) {
            staticShadowReady_[slot] = false;
            render(shadowMaps_, drawStaticGeometry);
            renderedLights_[slot] = frame.points[i];
            staticShadowReady_[slot] = true;
        }
        if (drawDynamicGeometry) {
            if (dynamicMayAffect && !(*dynamicMayAffect)(light)) {
                dynamicShadowReady_[slot] = false;
            } else if (!dynamicShadowReady_[slot] || lightChanged) {
                dynamicShadowReady_[slot] = false;
                render(dynamicShadowMaps_, *drawDynamicGeometry);
                dynamicShadowReady_[slot] = true;
            }
        }
        shadowReady_[i] = true;
    }
    staticVersionValid_ = version != nullptr;
    if (version) staticVersion_ = *version;
    dynamicVersionValid_ = dynamicVersion != nullptr;
    if (dynamicVersion) dynamicVersion_ = *dynamicVersion;
}

void LightingRenderer::Apply(const Shader& shader, const LightingFrame& frame) const {
    for (std::size_t i = 0; i < frame.points.size(); ++i) {
        const PointLight& light = frame.points[i].light;
        if (light.castsShadows) {
            if (i >= shadowReady_.size() || !shadowReady_[i] || i >= shadowSlots_.size() ||
                shadowSlots_[i] < 0 || static_cast<std::size_t>(shadowSlots_[i]) >= renderedLights_.size())
                throw std::logic_error("Render point-light shadows for the current frame before applying lighting.");
            const LightEntry& rendered = renderedLights_[static_cast<std::size_t>(shadowSlots_[i])];
            if (rendered.id != frame.points[i].id || rendered.light.position != light.position ||
                ShadowRange(rendered.light) != ShadowRange(light))
                throw std::logic_error("Render point-light shadows for the current frame before applying lighting.");
        }
    }
    LoadGL();
    shader.Use();
    SetVec3(shader, "uSunDirection", frame.environment.sunDirection);
    SetVec3(shader, "uSunColor", frame.environment.sunColor);
    SetVec3(shader, "uAmbientColor", frame.environment.ambientColor);
    SetVec3(shader, "uViewPosition", frame.viewPosition);
    shader.SetInt("uUnlit", 0);
    MaterialTextures::Disable(shader);
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    if (maxTexels < 3 || frame.points.size() > static_cast<std::size_t>(maxTexels / 3) ||
        frame.points.size() > static_cast<std::size_t>((std::numeric_limits<int>::max)()))
        throw std::runtime_error("Point-light data exceeds the OpenGL texture-buffer capacity.");
    shader.SetInt("uPointLightCount", static_cast<int>(frame.points.size()));
    shader.SetInt("uPointShadowMaps", 2);
    shader.SetInt("uPointLightData", 3);
    shader.SetInt("uChunkLightIndices", 5);
    shader.SetInt("uSkyPages", 6);
    shader.SetInt("uSkyValues", 7);
    shader.SetInt("uSkyEnabled", skyPageTexture_ && skyLightTexture_ ? 1 : 0);
    shader.SetInt("uUseChunkLightList", 0);
    shader.SetInt("uDynamicPointShadowMaps", 4);
    shader.SetInt("uHasDynamicPointShadows", dynamicShadows_ ? 1 : 0);
    GLint previousUnit = 0, previousBuffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
    glGetIntegerv(GL_TEXTURE_BUFFER_BINDING, &previousBuffer);
    if (!lightBuffer_) genBuffers(1, &lightBuffer_);
    if (!lightTexture_) glGenTextures(1, &lightTexture_);
    std::vector<glm::vec4> data;
    data.reserve(frame.points.size() * 3);
    for (std::size_t i = 0; i < frame.points.size(); ++i) {
        const PointLight& light = frame.points[i].light;
        data.emplace_back(light.position, light.range);
        data.emplace_back(light.color, light.intensity);
        const int slot = light.castsShadows ? shadowSlots_[i] : -1;
        const bool dynamicReady = dynamicShadows_ && slot >= 0 &&
            static_cast<std::size_t>(slot) < dynamicShadowReady_.size() && dynamicShadowReady_[slot];
        data.emplace_back(ShadowRange(light), light.castsShadows ? 1.0f : 0.0f,
                          dynamicReady ? 1.0f : 0.0f, static_cast<float>(slot));
    }
    if (data.empty()) data.emplace_back(0.0f);
    bindBuffer(GL_TEXTURE_BUFFER, lightBuffer_);
    bufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(data.size() * sizeof(glm::vec4)),
               data.data(), GL_DYNAMIC_DRAW);
    activeTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_BUFFER, lightTexture_);
    texBuffer(GL_TEXTURE_BUFFER, GL_RGBA32F, lightBuffer_);
    bindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(previousBuffer));
    activeTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, shadowMaps_);
    activeTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_CUBE_MAP_ARRAY, dynamicShadowMaps_);
    activeTexture(GL_TEXTURE6);
    glBindTexture(GL_TEXTURE_BUFFER, skyPageTexture_);
    activeTexture(GL_TEXTURE7);
    glBindTexture(GL_TEXTURE_BUFFER, skyLightTexture_);
    activeTexture(previousUnit);
}

void LightingRenderer::ApplyUnlit(const Shader& shader) {
    shader.Use();
    shader.SetVec3("uSunDirection", 0, 1, 0);
    shader.SetVec3("uSunColor", 0, 0, 0);
    shader.SetVec3("uAmbientColor", 1, 1, 1);
    shader.SetInt("uPointLightCount", 0);
    shader.SetInt("uPointShadowMaps", 2);
    shader.SetInt("uPointLightData", 3);
    shader.SetInt("uChunkLightIndices", 5);
    shader.SetInt("uSkyPages", 6);
    shader.SetInt("uSkyValues", 7);
    shader.SetInt("uSkyEnabled", 0);
    shader.SetInt("uUseChunkLightList", 0);
    shader.SetInt("uDynamicPointShadowMaps", 4);
    shader.SetInt("uHasDynamicPointShadows", 0);
    shader.SetInt("uUnlit", 1);
    MaterialTextures::Disable(shader);
}

void LightingRenderer::AppendAffectingLights(const LightingFrame& frame, glm::vec3 min, glm::vec3 max,
                                              std::vector<std::uint32_t>& indices) {
    if (frame.points.size() > static_cast<size_t>((std::numeric_limits<std::uint32_t>::max)()))
        throw std::runtime_error("Too many point lights for chunk light indices.");
    for (size_t i = 0; i < frame.points.size(); ++i) {
        const PointLight& light = frame.points[i].light;
        const glm::dvec3 position(light.position);
        const glm::dvec3 nearest = glm::clamp(position, glm::dvec3(min), glm::dvec3(max));
        const glm::dvec3 delta = position - nearest;
        if (glm::dot(delta, delta) <= double(light.range) * double(light.range))
            indices.push_back(static_cast<std::uint32_t>(i));
    }
}

void LightingRenderer::UploadChunkLightIndices(const std::vector<std::uint32_t>& indices) const {
    LoadGL();
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    if (maxTexels < 1 || indices.size() > static_cast<size_t>(maxTexels) ||
        indices.size() > static_cast<size_t>((std::numeric_limits<int>::max)()))
        throw std::runtime_error("Chunk light indices exceed the OpenGL texture-buffer capacity.");
    GLint previousUnit = 0, previousBuffer = 0;
    glGetIntegerv(GL_ACTIVE_TEXTURE, &previousUnit);
    glGetIntegerv(GL_TEXTURE_BUFFER_BINDING, &previousBuffer);
    if (!chunkLightBuffer_) genBuffers(1, &chunkLightBuffer_);
    if (!chunkLightTexture_) glGenTextures(1, &chunkLightTexture_);
    const std::uint32_t zero = 0;
    bindBuffer(GL_TEXTURE_BUFFER, chunkLightBuffer_);
    bufferData(GL_TEXTURE_BUFFER, static_cast<GLsizeiptr>(
        (indices.empty() ? 1 : indices.size()) * sizeof(std::uint32_t)),
        indices.empty() ? &zero : indices.data(), GL_DYNAMIC_DRAW);
    activeTexture(GL_TEXTURE5);
    glBindTexture(GL_TEXTURE_BUFFER, chunkLightTexture_);
    texBuffer(GL_TEXTURE_BUFFER, GL_R32UI, chunkLightBuffer_);
    bindBuffer(GL_TEXTURE_BUFFER, static_cast<GLuint>(previousBuffer));
    activeTexture(previousUnit);
    if (glGetError() != GL_NO_ERROR)
        throw std::runtime_error("Failed to upload chunk light indices.");
}

std::size_t LightingRenderer::ChunkLightIndexCapacity() const {
    LoadGL();
    GLint maxTexels = 0;
    glGetIntegerv(GL_MAX_TEXTURE_BUFFER_SIZE, &maxTexels);
    if (maxTexels < 1) throw std::runtime_error("OpenGL reports an invalid texture-buffer capacity.");
    return std::min(static_cast<size_t>(maxTexels),
                    static_cast<size_t>((std::numeric_limits<int>::max)()));
}
