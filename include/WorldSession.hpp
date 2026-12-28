#pragma once

#include <unordered_map>

#include <SDL3/SDL.h>

#include "AppContext.hpp"
#include "BlockLighting.hpp"
#include "DebugCLI.hpp"
#include "HandModel.hpp"
#include "LightingRenderer.hpp"
#include "PlayerModel.hpp"
#include "Shader.hpp"
#include "Skylight.hpp"
#include "WorldFile.hpp"

// Handles all frame logic for the PLAYING and PAUSE_MENU game states:
//   - keyboard/mouse input while in-world
//   - physics stepping
//   - 3D world rendering
//   - in-world ImGui overlay (debug window, hotbar, pause menu)
struct WorldSession {
	LightingScene lighting;
	struct IVec3Hash {
		size_t operator()(const glm::ivec3& v) const noexcept {
			size_t h = static_cast<size_t>(v.x) * 2654435761u;
			h ^= static_cast<size_t>(v.y) * 805459861u;
			h ^= static_cast<size_t>(v.z) * 3674653429u;
			return h;
		}
	};

	// Debug-view toggles
	bool debugView          = true;
	bool debugWireframe     = false;
	bool debugLookedAtBlock = false;
	bool debugLookedAtFace  = true;
	bool debugLookedAtData  = true;
	bool debugWireframeOnly = false;
	bool debugStance        = true;
	bool debugVelocity      = true;
	bool showGameplayUi     = true;
	bool thirdPersonView    = false;

	// Crawl-toggle edge-detect state
	bool prevCrawlComboDown   = false;
	bool crawlToggleThisFrame = false;

	// Sprint state
	bool isSprinting_ = false;

	// Flying state (structure sessions only)
	bool     isFlying       = false;
	uint64_t lastSpaceTapMs = 0;

	// Accumulated mouse motion for the current frame (reset at frame start by caller)
	float mouseDeltaX = 0.0f;
	float mouseDeltaY = 0.0f;
	double temperatureTickAccum_ = 0.0;
	std::unordered_map<glm::ivec3, double, IVec3Hash> iceThawCredits_;

	// Called when transitioning from a menu into gameplay.
	// Sets spawn position, world save path, and enables mouse capture.
	// `savePath` is the file to save to; if empty the seed-based default path is used.
	void Enter(AppContext& ctx, const WorldFile::Header& header, const std::string& savePath = "",
	           bool captureMouse = true);

	// Feed one SDL event to the world session. Only acts while PLAYING or PAUSE_MENU.
	void ProcessEvent(const SDL_Event& event, AppContext& ctx);

	struct FrameTimings {
		double simulation = 0, meshes = 0, fluids = 0, sunShadows = 0, lights = 0;
		double skylight = 0, pointShadows = 0, draw = 0;
	};
	// Run one full frame: physics update, 3D render, ImGui overlay (including
	// debugOverlay.NewFrame / Render). Optional timings measure CPU stages without waiting for the GPU.
	// Returns true if the player chose "Save and Quit" and we returned to MAIN_MENU.
	bool Frame(double dt, int displayedFps, int winW, int winH, AppContext& ctx, FrameTimings* timings = nullptr);
	bool SetHeldAnimationState(const std::string& state) { return handModel_.SetAnimationState(state); }

private:
	void DrawShadowGeometry(const AppContext& ctx, const glm::mat4& matrix);
	void DrawStaticShadowGeometry(const AppContext& ctx, const glm::mat4& matrix);
	void DrawDynamicShadowGeometry(const AppContext& ctx, const glm::mat4& matrix);
	void DrawLightingEditor(const AppContext& ctx, int winW);
	void UpdateFluidState(AppContext& ctx, bool sprinting);
	void StepTemperatureTransforms(double dt, AppContext& ctx);
	void UpdateSkylight(AppContext& ctx);
	bool EnsureShadowResources();
	glm::mat4 BuildLightSpaceMatrix(const AppContext& ctx) const;
	void RenderShadowPass(const AppContext& ctx, const glm::mat4& lightSpaceMatrix, int winW, int winH);

	HandModel handModel_;
	PlayerModel playerModel_;
	DebugCLI  debugCli_;
	Shader    skinShader_;
	Shader    shadowShader_;
	Shader    shadowSkinShader_;
	Shader    fluidShader_;
	Skylight  skylight_;
	LightingRenderer lightingRenderer_;
	BlockLighting blockLighting_;
	std::vector<Grid::FloatBlock> fallingVisual_;
	std::uint64_t fallingShadowRevision_ = 0;
	LightId   followingLight_ = 0;
	double    fluidTickAccum_ = 0.0;
	GLuint    shadowFramebuffer_ = 0;
	GLuint    shadowDepthTexture_ = 0;
	int       shadowMapSize_ = 4096;
};
