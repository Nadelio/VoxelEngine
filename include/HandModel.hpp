#pragma once

#include <cstdint>
#include <memory>
#include <string>

#include <SDL3/SDL_opengl.h>

#include "AtlasTexture.hpp"
#include "BlockRegistry.hpp"
#include "CubeMesh.hpp"
#include "FluidRegistry.hpp"
#include "Shader.hpp"
#include "SkinUV.hpp"
#include "SkinTexture.hpp"

class LightingRenderer;
struct LightingFrame;

class HandModel {
public:
    HandModel() = default;
    ~HandModel();

    HandModel(const HandModel&) = delete;
    HandModel& operator=(const HandModel&) = delete;

    bool Initialize();
    bool LoadSkin(const std::string& skinPath);

    void TriggerSwing();
    void TriggerPoint();
    void Update(float dtSeconds);
    bool SetAnimationState(const std::string& state);
    void SetAnimationButton(bool left, bool pressed);
    void CancelAnimationInput();
    const std::string& AnimationState() const { return animation_.State(); }

    void SetBlock(uint32_t blockID, const BlockRegistry& registry, const AtlasTexture& atlas);
    void SetFluid(const FluidData& fd, const AtlasTexture& atlas);
    void ClearBlock();
    const BlockData* HeldBlock() const { return hasHeldBlock_ ? heldBlockData_ : nullptr; }
    glm::mat4 HeldWorldModel(const glm::mat4& firstPersonView) const;
    glm::mat4 HeldLightWorldModel(const glm::mat4& firstPersonView) const;

    void Draw(
        Shader& blockShader,
        Shader& skinShader,
        const AtlasTexture& blockAtlas,
        int viewportWidth,
        int viewportHeight,
        const glm::mat4& firstPersonView = glm::mat4(1.0f),
        const LightingRenderer* lighting = nullptr,
        const LightingFrame* frame = nullptr,
        const glm::mat4& lightSpaceMatrix = glm::mat4(1.0f)
    ) const;

private:
    bool initializeArmMeshes();
    glm::mat4 RootModel() const;
    glm::mat4 HeldModel() const;
    void RefreshAnimatedMesh();
    void StartInteractionState(const std::string& state);

    static bool loadGLFunctions();
    static void destroyMesh(GLuint& vao, GLuint& vbo, GLuint& ebo);

    static bool createCubeMeshWithUV(const SkinUV::Cube& cubeUV, GLuint& outVao, GLuint& outVbo, GLuint& outEbo);

    SkinTexture skinTexture_;
    CubeMesh heldBlockMesh_;
    BlockAnimationPlayer animation_;
    bool leftPressed_ = false;
    bool rightPressed_ = false;

    GLuint armVao_ = 0;
    GLuint armVbo_ = 0;
    GLuint armEbo_ = 0;

    GLuint sleeveVao_ = 0;
    GLuint sleeveVbo_ = 0;
    GLuint sleeveEbo_ = 0;

    bool initialized_ = false;
    bool hasHeldBlock_ = false;
    uint32_t heldBlockID_ = 0;
    const BlockData* heldBlockData_ = nullptr;
    const FluidData* heldFluidData_ = nullptr;
    const AtlasTexture* heldAtlas_ = nullptr;
    std::shared_ptr<AtlasTexture> heldCustomAtlas_;

    float swingT_ = 1.0f;
    float pointT_ = 1.0f;
    float idleT_ = 0.0f;

    static constexpr float kSwingDuration = 0.18f;
    static constexpr float kPointDuration = 0.12f;
};
