#include "WorldSession.hpp"
#include "MenuSession.hpp"

#include <cstdio>
#include <cmath>
#include <filesystem>
#include <stdexcept>
#include <vector>

#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

#include <glm/glm.hpp>
#include <glm/gtc/matrix_transform.hpp>
#define GLM_ENABLE_EXPERIMENTAL
#include <glm/gtx/norm.hpp>

#include <imgui.h>

#include "AssetLoader.hpp"
#include "Camera.hpp"
#include "GameUI.hpp"
#include "Grid.hpp"
#include "HandModel.hpp"
#include "Keybinds.hpp"
#include "Physics.hpp"
#include "RegistryValidation.hpp"
#include "Shader.hpp"
#include "StructureFile.hpp"
#include "TerrainGen.hpp"
#include "TransparentRenderQueue.hpp"
#include "WorldFile.hpp"

namespace {
	PFNGLGENFRAMEBUFFERSPROC wglGenFramebuffers = nullptr;
	PFNGLBINDFRAMEBUFFERPROC wglBindFramebuffer = nullptr;
	PFNGLFRAMEBUFFERTEXTURE2DPROC wglFramebufferTexture2D = nullptr;
	PFNGLCHECKFRAMEBUFFERSTATUSPROC wglCheckFramebufferStatus = nullptr;
	PFNGLDELETEFRAMEBUFFERSPROC wglDeleteFramebuffers = nullptr;
	PFNGLACTIVETEXTUREPROC wglActiveTexture = nullptr;
	bool gShadowGlLoaded = false;

	bool LoadShadowGlFunctions() {
		if(gShadowGlLoaded) {
			return true;
		}
		wglGenFramebuffers = reinterpret_cast<PFNGLGENFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glGenFramebuffers"));
		wglBindFramebuffer = reinterpret_cast<PFNGLBINDFRAMEBUFFERPROC>(SDL_GL_GetProcAddress("glBindFramebuffer"));
		wglFramebufferTexture2D = reinterpret_cast<PFNGLFRAMEBUFFERTEXTURE2DPROC>(SDL_GL_GetProcAddress("glFramebufferTexture2D"));
		wglCheckFramebufferStatus = reinterpret_cast<PFNGLCHECKFRAMEBUFFERSTATUSPROC>(SDL_GL_GetProcAddress("glCheckFramebufferStatus"));
		wglDeleteFramebuffers = reinterpret_cast<PFNGLDELETEFRAMEBUFFERSPROC>(SDL_GL_GetProcAddress("glDeleteFramebuffers"));
		wglActiveTexture = reinterpret_cast<PFNGLACTIVETEXTUREPROC>(SDL_GL_GetProcAddress("glActiveTexture"));
		gShadowGlLoaded = wglGenFramebuffers && wglBindFramebuffer && wglFramebufferTexture2D && wglCheckFramebufferStatus && wglDeleteFramebuffers && wglActiveTexture;
		return gShadowGlLoaded;
	}
}

bool WorldSession::EnsureShadowResources() {
	if(shadowFramebuffer_ != 0 && shadowDepthTexture_ != 0) {
		return true;
	}
	if(!LoadShadowGlFunctions()) {
		std::fprintf(stderr, "Warning: shadow framebuffer functions unavailable.\n");
		return false;
	}

	glGenTextures(1, &shadowDepthTexture_);
	glBindTexture(GL_TEXTURE_2D, shadowDepthTexture_);
	GLint maxTextureSize = 0;
	glGetIntegerv(GL_MAX_TEXTURE_SIZE, &maxTextureSize);
	if(maxTextureSize > 0 && shadowMapSize_ > maxTextureSize) {
		shadowMapSize_ = maxTextureSize;
	}

	glTexImage2D(GL_TEXTURE_2D, 0, GL_DEPTH_COMPONENT32F, shadowMapSize_, shadowMapSize_, 0, GL_DEPTH_COMPONENT, GL_FLOAT, nullptr);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_BORDER);
	glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_BORDER);
	const float borderColor[4] = {1.0f, 1.0f, 1.0f, 1.0f};
	glTexParameterfv(GL_TEXTURE_2D, GL_TEXTURE_BORDER_COLOR, borderColor);

	wglGenFramebuffers(1, &shadowFramebuffer_);
	wglBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer_);
	wglFramebufferTexture2D(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_TEXTURE_2D, shadowDepthTexture_, 0);
	glDrawBuffer(GL_NONE);
	glReadBuffer(GL_NONE);
	const bool ok = wglCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
	wglBindFramebuffer(GL_FRAMEBUFFER, 0);
	if(!ok) {
		std::fprintf(stderr, "Warning: shadow framebuffer is incomplete.\n");
		return false;
	}
	return true;
}

glm::mat4 WorldSession::BuildLightSpaceMatrix(const AppContext& ctx) const {
	const glm::vec3 focus = ctx.player->position + glm::vec3(0.0f, 4.0f, 0.0f);
	const glm::vec3 lightDir = -lighting.Environment().sunDirection;
	const glm::vec3 lightPos = focus - lightDir * 42.0f;
	const glm::vec3 lightUp = std::abs(lightDir.y) > 0.99f
		? glm::vec3(0.0f, 0.0f, 1.0f) : glm::vec3(0.0f, 1.0f, 0.0f);
	const glm::mat4 lightView = glm::lookAt(lightPos, focus, lightUp);
	const glm::mat4 lightProj = glm::ortho(-30.0f, 30.0f, -30.0f, 30.0f, 1.0f, 96.0f);
	glm::mat4 lightSpace = lightProj * lightView;

	const float halfSize = static_cast<float>(shadowMapSize_) * 0.5f;
	glm::vec4 shadowOrigin = lightSpace * glm::vec4(0.0f, 0.0f, 0.0f, 1.0f);
	shadowOrigin /= shadowOrigin.w;
	const glm::vec2 projected = glm::vec2(shadowOrigin) * halfSize;
	const glm::vec2 snapped = glm::round(projected);
	const glm::vec2 offset = (snapped - projected) / halfSize;
	glm::mat4 snapMatrix(1.0f);
	snapMatrix[3][0] = offset.x;
	snapMatrix[3][1] = offset.y;
	return snapMatrix * lightSpace;
}

void WorldSession::RenderShadowPass(const AppContext& ctx, const glm::mat4& lightSpaceMatrix, int winW, int winH) {
	if(!EnsureShadowResources() || shadowShader_.Program() == 0 || shadowSkinShader_.Program() == 0) {
		return;
	}

	wglBindFramebuffer(GL_FRAMEBUFFER, shadowFramebuffer_);
	glViewport(0, 0, shadowMapSize_, shadowMapSize_);
	glClear(GL_DEPTH_BUFFER_BIT);
	glCullFace(GL_FRONT);
	glEnable(GL_POLYGON_OFFSET_FILL);
	glPolygonOffset(1.1f, 2.0f);

	DrawShadowGeometry(ctx, lightSpaceMatrix);

	glDisable(GL_POLYGON_OFFSET_FILL);
	glCullFace(GL_BACK);
	wglBindFramebuffer(GL_FRAMEBUFFER, 0);
	glViewport(0, 0, winW, winH);
}

void WorldSession::DrawShadowGeometry(const AppContext& ctx, const glm::mat4& lightSpaceMatrix) {
	DrawStaticShadowGeometry(ctx, lightSpaceMatrix);
	DrawDynamicShadowGeometry(ctx, lightSpaceMatrix);
}

void WorldSession::DrawStaticShadowGeometry(const AppContext& ctx, const glm::mat4& lightSpaceMatrix) {
	ctx.grid->DrawShadowMap(shadowShader_, *ctx.blockAtlas, lightSpaceMatrix);
}

void WorldSession::DrawDynamicShadowGeometry(const AppContext& ctx, const glm::mat4& lightSpaceMatrix) {
	if(!fallingVisual_.empty()) {
		ctx.grid->DrawFloatBlocksShadow(fallingVisual_, shadowShader_, *ctx.blockAtlas, lightSpaceMatrix);
	}
	if(ctx.gameState == GameState::PLAYING) {
		playerModel_.DrawShadow(shadowSkinShader_, lightSpaceMatrix);
	}
}

void WorldSession::UpdateFluidState(AppContext& ctx, bool sprinting) {
	ctx.player->fluidState = Physics::FluidState::NONE;
	if (!ctx.fluidGrid) return;

	const float feetY = ctx.player->position.y - ctx.player->eyeFromFeet;
	const glm::vec3 fullMin{
		ctx.player->position.x - ctx.player->radius,
		feetY,
		ctx.player->position.z - ctx.player->radius};
	const glm::vec3 fullMax{
		ctx.player->position.x + ctx.player->radius,
		ctx.player->position.y + (ctx.player->height - ctx.player->eyeFromFeet),
		ctx.player->position.z + ctx.player->radius};
	if (!ctx.fluidGrid->HasFluidInAABB(fullMin, fullMax)) return;

	const float shoulderY = feetY + ctx.player->height * 0.72f;
	const glm::vec3 shoulderMin{fullMin.x, shoulderY - 0.15f, fullMin.z};
	const glm::vec3 shoulderMax{fullMax.x, shoulderY + 0.15f, fullMax.z};
	const bool swimming = sprinting &&
		ctx.fluidGrid->HasFluidInAABB(shoulderMin, shoulderMax);
	ctx.player->fluidState = swimming
		? Physics::FluidState::SWIMMING
		: Physics::FluidState::WADING;
}

void WorldSession::StepTemperatureTransforms(double dt, AppContext& ctx) {
	if(!ctx.grid || !ctx.blockRegistry) return;

	TerrainGen::Params temperatureParams;
	temperatureParams.seed = ctx.currentWorldHeader.seed;
	if(ctx.currentWorldHeader.worldType == WorldFile::WorldType::SingleBiome)
		temperatureParams.forceBiome = ctx.currentWorldHeader.singleBiome;

	const auto temperatureAt = [&](const glm::ivec3& pos) {
		return TerrainGen::SampleTemperature(
			static_cast<float>(pos.x), static_cast<float>(pos.z), temperatureParams);
	};

	std::unordered_map<glm::ivec3, double, IVec3Hash> nextThawCredits;
	const auto& temperatureBlocks = ctx.grid->TemperatureBlocks();
	const std::vector<glm::ivec3> updatingBlocks(temperatureBlocks.begin(), temperatureBlocks.end());
	for(const glm::ivec3& pos : updatingBlocks) {
		const uint32_t blockID = ctx.grid->GetBlockID(pos);
		const BlockData* block = ctx.blockRegistry->Get(blockID);
		if(!block || !block->temperatureTransform.enabled) continue;

		const float temperature = temperatureAt(pos);
		const BlockTemperatureRule& rule = block->temperatureTransform;
		if(temperature < rule.temperatureMin || temperature > rule.temperatureMax) {
			iceThawCredits_.erase(pos);
			continue;
		}

		double& credits = iceThawCredits_[pos];
		credits += dt;
		nextThawCredits[pos] = credits;
		if(credits < std::max(0.1f, rule.delaySeconds)) return;

		uint32_t fluidID = rule.replacementID;
		if(!rule.replacementName.empty()) {
			const FluidData* fluid = ctx.fluidRegistry
				? ctx.fluidRegistry->GetByName(rule.replacementName)
				: nullptr;
			if(fluid) fluidID = fluid->fluidID;
		}

		const FluidData* replacement = ctx.fluidRegistry
			? ctx.fluidRegistry->Get(fluidID)
			: nullptr;
		if(!replacement) continue;

		if(ctx.grid->RemoveBlock(pos)) {
			ctx.fluidGrid->SetFluid(pos.x, pos.y, pos.z, fluidID,
			                        static_cast<uint8_t>(replacement->sourceLevel), true);
		}
		iceThawCredits_.erase(pos);
	}
	iceThawCredits_ = std::move(nextThawCredits);
}

void WorldSession::UpdateSkylight(AppContext& ctx) {
	std::vector<glm::ivec3> targets;
	const auto addTarget = [&](glm::vec3 pos) {
		targets.push_back(Skylight::ChunkCoord(glm::ivec3(glm::floor(pos + 0.5f))));
	};
	addTarget(ctx.player->position);
	for(const Grid::FloatBlock& block : fallingVisual_) addTarget(block.pos);
	if(ctx.fluidGrid)
		ctx.fluidGrid->VisitFluidChunks([&](glm::ivec3 coord) { targets.push_back(coord); });
	if(skylight_.Update(*ctx.grid, *ctx.blockAtlas, targets))
		skylight_.Upload();
	lightingRenderer_.SetSkylight(skylight_.PageTexture(), skylight_.LightTexture());
}

void WorldSession::Enter(AppContext& ctx, const WorldFile::Header& header, const std::string& savePath,
                         bool captureMouse) {
	lighting.Clear();
	blockLighting_.Clear();
	followingLight_ = 0;
	ctx.currentSeed        = header.seed;
	ctx.currentWorldHeader = header;
	temperatureTickAccum_ = 0.0;
	iceThawCredits_.clear();
	if (!savePath.empty()) {
		ctx.worldSavePath = savePath;
	} else {
		const std::string filename = "worlds/" + std::to_string(ctx.currentSeed) + ".world";
		if(const char* base = SDL_GetBasePath())
			ctx.worldSavePath = std::string(base) + filename;
		else
			ctx.worldSavePath = filename;
	}

	ctx.grid->RebuildAll(*ctx.blockAtlas);

	if (!handModel_.Initialize()) {
		std::fprintf(stderr, "Warning: HandModel initialization failed.\n");
	}
	if (!playerModel_.Initialize()) {
		std::fprintf(stderr, "Warning: PlayerModel initialization failed.\n");
	}

	if (skinShader_.Program() == 0) {
		const auto resolveAsset = [](const std::string& rel) -> std::string {
			if(const char* base = SDL_GetBasePath()) {
				return (std::filesystem::path(base) / rel).string();
			}
			return rel;
		};
		const std::string skinVert = resolveAsset("assets/shaders/skin.vert");
		const std::string skinFrag = resolveAsset("assets/shaders/skin.frag");
		if (!skinShader_.LoadFromFiles(skinVert, skinFrag)) {
			std::fprintf(stderr, "Warning: HandModel skin shader load failed.\n");
		}
	}
	if (shadowShader_.Program() == 0) {
		const auto resolveAsset = [](const std::string& rel) -> std::string {
			if(const char* base = SDL_GetBasePath()) {
				return (std::filesystem::path(base) / rel).string();
			}
			return rel;
		};
		shadowShader_.LoadFromFiles(resolveAsset("assets/shaders/shadow_depth.vert"), resolveAsset("assets/shaders/shadow_depth.frag"));
		shadowSkinShader_.LoadFromFiles(resolveAsset("assets/shaders/shadow_skin.vert"), resolveAsset("assets/shaders/shadow_skin.frag"));
	}
	if (fluidShader_.Program() == 0) {
		const auto resolveAsset = [](const std::string& rel) -> std::string {
			if(const char* base = SDL_GetBasePath()) {
				return (std::filesystem::path(base) / rel).string();
			}
			return rel;
		};
		if (!fluidShader_.LoadFromFiles(resolveAsset("assets/shaders/fluid.vert"),
		                                resolveAsset("assets/shaders/fluid.frag"))) {
			std::fprintf(stderr, "Error: fluid shader load failed — fluids will not be rendered.\n");
		} else {
			std::fprintf(stderr, "[FluidDebug] Fluid shader loaded OK (program=%u).\n", fluidShader_.Program());
		}
	} else {
		std::fprintf(stderr, "[FluidDebug] Fluid shader already loaded (program=%u).\n", fluidShader_.Program());
	}
	if (ctx.fluidRegistry) {
		std::fprintf(stderr, "[FluidDebug] Fluids in registry: %zu\n", ctx.fluidRegistry->Fluids().size());
	}
	fluidTickAccum_ = 0.0;
	(void)EnsureShadowResources();

	{
		const auto resolveAsset = [](const std::string& rel) -> std::string {
			if(const char* base = SDL_GetBasePath()) {
				return (std::filesystem::path(base) / rel).string();
			}
			return rel;
		};
		const std::string skinPath = !ctx.selectedSkinPath.empty()
			? ctx.selectedSkinPath
			: resolveAsset("assets/textures/skins/Debug.png");
		if(!handModel_.LoadSkin(skinPath)) {
			std::fprintf(stderr, "Warning: HandModel skin load failed at '%s'.\n", skinPath.c_str());
		}
		if(!playerModel_.LoadSkin(skinPath)) {
			std::fprintf(stderr, "Warning: PlayerModel skin load failed at '%s'.\n", skinPath.c_str());
		}

		if(!ctx.selectedCapePath.empty() && ctx.capeEnabled) {
			if(!playerModel_.LoadCape(ctx.selectedCapePath)) {
				std::fprintf(stderr, "Warning: PlayerModel cape load failed at '%s'.\n", ctx.selectedCapePath.c_str());
			} else {
				playerModel_.SetCapeEnabled(true);
			}
		} else {
			playerModel_.SetCapeEnabled(false);
		}
	}

	if (header.hasPlayerPos && !ctx.isStructureSession) {
		ctx.physics->teleportTo(*ctx.player, header.playerPos, ctx.camera);
	} else {
		float spawnYf;
		if (ctx.isStructureSession) {
			spawnYf = static_cast<float>(ctx.structureOrigin.y) + 2.0f;
		} else if (header.worldType == WorldFile::WorldType::Superflat) {
			int surfY = 0;
			for (const auto& l : header.superflatLayers) surfY += l.thickness;
			spawnYf = static_cast<float>(surfY) + 2.0f;
		} else {
			TerrainGen::Params spawnParams{};
			spawnParams.seed = header.seed;
			spawnYf = static_cast<float>(
				TerrainGen::SampleSurfaceY(0.5f, 0.5f, spawnParams)) + 2.0f;
		}
		ctx.physics->teleportTo(*ctx.player, {0.5f, spawnYf, 0.5f}, ctx.camera);
	}

	isFlying       = false;
	lastSpaceTapMs = 0;

	// Prepare the initial light volume before gameplay starts, not on its first frame.
	UpdateSkylight(ctx);
	const auto& blocks = ctx.blockRegistry->Blocks();
	if(std::any_of(blocks.begin(), blocks.end(), [](const auto& entry) { return entry.second.emitsLight.has_value(); }))
		lightingRenderer_.ReserveShadows(BlockLighting::ShadowBudget);

	if(captureMouse && !SDL_SetWindowRelativeMouseMode(ctx.window, true)) {
		std::fprintf(stderr, "Warning: could not enable relative mouse mode: %s\n", SDL_GetError());
	}
}

void WorldSession::ProcessEvent(const SDL_Event& event, AppContext& ctx) {
	if(event.type == SDL_EVENT_WINDOW_FOCUS_LOST || ctx.gameState != GameState::PLAYING)
		handModel_.CancelAnimationInput();
	if(ctx.gameState != GameState::PLAYING && ctx.gameState != GameState::PAUSE_MENU) return;

	if(event.type == SDL_EVENT_KEY_DOWN && ctx.gameState == GameState::PLAYING) {
		const SDL_Scancode sc      = event.key.scancode;
		const bool* const  kbState = SDL_GetKeyboardState(nullptr);
		const bool nonRepeat = !event.key.repeat;

		if(debugCli_.isOpen) {
			if(sc == SDL_SCANCODE_ESCAPE) {
				debugCli_.Close(ctx);
			}
			return;
		}
		if(nonRepeat && ChordPressed(sc, kbState, ctx.keybinds->open_cli)) {
			handModel_.CancelAnimationInput();
			debugCli_.Open(ctx);
			return;
		}

		if(ChordPressed(sc, kbState, ctx.keybinds->pause)) {
			ctx.gameState = GameState::PAUSE_MENU;
			SDL_SetWindowRelativeMouseMode(ctx.window, false);
		}
		if(nonRepeat && ChordPressed(sc, kbState, ctx.keybinds->ui_toggle))   { showGameplayUi = !showGameplayUi; }
		if(nonRepeat && ChordPressed(sc, kbState, ctx.keybinds->screenshot))  { ctx.screenshotRequested = true; }
		if(nonRepeat && ChordPressed(sc, kbState, ctx.keybinds->view_toggle)) { thirdPersonView = !thirdPersonView; }
		if(nonRepeat && ctx.toggleSprint && ChordPressed(sc, kbState, ctx.keybinds->sprint)) { isSprinting_ = !isSprinting_; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_toggle))         { debugView          = !debugView; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_wireframe))      { debugWireframe     = !debugWireframe; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_block))          { debugLookedAtBlock = !debugLookedAtBlock; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_face))           { debugLookedAtFace  = !debugLookedAtFace; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_data))           { debugLookedAtData  = !debugLookedAtData; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_wireframe_only)) { debugWireframeOnly = !debugWireframeOnly; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_stance))         { debugStance        = !debugStance; }
		if(ChordPressed(sc, kbState, ctx.keybinds->debug_velocity))       { debugVelocity      = !debugVelocity; }

		if(ChordPressed(sc, kbState, ctx.keybinds->debug_reload)) {
			// Hot-reload physics constants
			PhysicsConstants reloaded;
			if(LoadPhysicsConstants(ctx.physicsConstantsPath, reloaded)) {
				*ctx.physicsConstants = reloaded;
				ctx.physics->SetConstants(*ctx.physicsConstants);
				std::fprintf(stderr, "Hot-reloaded physics_constants.data\n");
			} else {
				std::fprintf(stderr, "Warning: hot-reload failed for '%s'\n", ctx.physicsConstantsPath.c_str());
			}
			// Blocks and fluids must be reloaded together because fluid IDs depend on the block count.
			BlockRegistry reloadedBlocks;
			FluidRegistry reloadedFluids;
			if(!LoadBlocks(ctx.blocksDataPath, ctx.blockAtlas, reloadedBlocks)) {
				std::fprintf(stderr, "Warning: hot-reload failed for '%s'\n", ctx.blocksDataPath.c_str());
			} else if(reloadedBlocks.AbsoluteIDCount() != ctx.blockRegistry->AbsoluteIDCount() ||
			          reloadedBlocks.AbsoluteIDCount() != ctx.fluidRegistry->IDOffset()) {
				std::fprintf(stderr, "Warning: block ID count changed; restart before reloading registries.\n");
			} else if(!LoadFluids(ctx.fluidsDataPath, ctx.blockAtlas, reloadedFluids,
			                      reloadedBlocks.AbsoluteIDCount())) {
				std::fprintf(stderr, "Warning: hot-reload failed for '%s'\n", ctx.fluidsDataPath.c_str());
			} else {
				WarnRegistryReferences(reloadedBlocks, ctx.biomeRegistry, &reloadedFluids);
				bool validFluids = true;
				ctx.fluidGrid->VisitFluids([&](glm::ivec3, uint32_t id, uint8_t, bool) {
					if(!reloadedFluids.Get(id)) validFluids = false;
				});
				if(!validFluids) {
					std::fprintf(stderr, "Warning: hot-reload would remove fluids present in the world.\n");
				} else {
					handModel_.ClearBlock();
					*ctx.blockRegistry = std::move(reloadedBlocks);
					*ctx.fluidRegistry = std::move(reloadedFluids);
					ctx.grid->SetRegistry(ctx.blockRegistry);
					ctx.grid->RebuildVisibility();
					ctx.fluidGrid->SetRegistry(ctx.fluidRegistry);
					ctx.fluidGrid->MarkAllDirty();
					std::fprintf(stderr, "Hot-reloaded block and fluid registries\n");
				}
			}
			// Hot-reload keybinds
			Keybinds reloadedKeybinds;
			if(LoadKeybinds(ctx.keybindsDataPath, reloadedKeybinds)) {
				*ctx.keybinds = reloadedKeybinds;
				std::fprintf(stderr, "Hot-reloaded keybinds.data\n");
			} else {
				std::fprintf(stderr, "Warning: hot-reload failed for '%s'\n", ctx.keybindsDataPath.c_str());
			}
		}

		if(ChordPressed(sc, kbState, ctx.keybinds->debug_save)) {
			if(ctx.isStructureSession) {
				StructureFile::Header sh;
				sh.origin = ctx.structureOrigin;
				namespace fs = std::filesystem;
				fs::create_directories(fs::path(ctx.worldSavePath).parent_path());
				if(StructureFile::Save(ctx.worldSavePath, sh, *ctx.grid)) {
					std::fprintf(stderr, "Structure saved to: %s\n", ctx.worldSavePath.c_str());
				} else {
					std::fprintf(stderr, "Warning: structure save failed for '%s'\n", ctx.worldSavePath.c_str());
				}
			} else {
				ctx.currentWorldHeader.playerPos    = ctx.player->position;
				ctx.currentWorldHeader.hasPlayerPos = true;
				std::filesystem::create_directories(ctx.worldsDir);
				if(WorldFile::Save(ctx.worldSavePath, ctx.currentWorldHeader, *ctx.grid, *ctx.fluidGrid)) {
					std::fprintf(stderr, "World saved to: %s\n", ctx.worldSavePath.c_str());
				} else {
					std::fprintf(stderr, "Warning: world save failed for '%s'\n", ctx.worldSavePath.c_str());
				}
			}
		}

		if(ChordPressed(sc, kbState, ctx.keybinds->debug_load)) {
			if(ctx.isStructureSession) {
				StructureFile::Header sh;
				if(StructureFile::Load(ctx.worldSavePath, sh, *ctx.grid)) {
					ctx.structureOrigin = sh.origin;
					ctx.grid->RebuildVisibility();
					std::fprintf(stderr, "Structure loaded from: %s\n", ctx.worldSavePath.c_str());
				} else {
					std::fprintf(stderr, "Warning: structure load failed for '%s'\n", ctx.worldSavePath.c_str());
				}
			} else {
				WorldFile::Header wfh;
				if(WorldFile::Load(ctx.worldSavePath, wfh, *ctx.grid, *ctx.fluidGrid,
				                   ctx.currentWorldHeader.legacyFluidOffset)) {
					ctx.currentWorldHeader = wfh;
					ctx.grid->RebuildVisibility();
					std::fprintf(stderr, "World loaded from: %s (seed %lld)\n", ctx.worldSavePath.c_str(), (long long)wfh.seed);
				} else {
					std::fprintf(stderr, "Warning: world load failed for '%s'\n", ctx.worldSavePath.c_str());
				}
			}
		}

		for(int i = 0; i < 9; ++i) {
			if(ChordPressed(sc, kbState, ctx.keybinds->hotbar[i])) {
				ctx.hotbar->SelectSlot(i);
				break;
			}
		}

		if(ctx.keybinds->crawl_toggle.isSequence &&
		   ChordPressed(sc, kbState, ctx.keybinds->crawl_toggle)) {
			crawlToggleThisFrame = true;
		}

		if(ctx.isStructureSession && sc == SDL_SCANCODE_SPACE && !event.key.repeat) {
			const uint64_t now = SDL_GetTicks();
			if(now - lastSpaceTapMs < 300u) {
				isFlying           = !isFlying;
				ctx.player->velocity.y = 0.0f;
				lastSpaceTapMs     = 0u;
			} else {
				lastSpaceTapMs = now;
			}
		}
	}

	if(ctx.gameState == GameState::PLAYING) {
		if(event.type == SDL_EVENT_MOUSE_BUTTON_UP) {
			if(event.button.button == SDL_BUTTON_LEFT) handModel_.SetAnimationButton(true, false);
			else if(event.button.button == SDL_BUTTON_RIGHT) handModel_.SetAnimationButton(false, false);
		}
		if(debugCli_.isOpen) return;

		if(event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) {
			if(event.button.button == SDL_BUTTON_LEFT) handModel_.SetAnimationButton(true, true);
			else if(event.button.button == SDL_BUTTON_RIGHT) handModel_.SetAnimationButton(false, true);
			// face neighbour offsets: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z
			constexpr glm::ivec3 kFaceOffset[6] = {
				{ 1,  0,  0}, {-1,  0,  0},
				{ 0,  1,  0}, { 0, -1,  0},
				{ 0,  0,  1}, { 0,  0, -1},
			};
			const Grid::LookedAtResult hit = ctx.grid->QueryLookedAt(*ctx.camera);

			if(event.button.button == SDL_BUTTON_LEFT) {
				if(hit.hit) {
					ctx.grid->RemoveBlock(hit.blockPos);
					handModel_.TriggerSwing();
				}
			} else if(event.button.button == SDL_BUTTON_MIDDLE) {
				if(hit.hit) {
					ctx.hotbar->SetSlot(ctx.hotbar->SelectedSlot(), hit.blockID);
					handModel_.TriggerPoint();
				}
			} else if(event.button.button == SDL_BUTTON_RIGHT) {
				if(hit.hit && hit.faceIndex >= 0) {
					const uint32_t selectedBlockID = ctx.hotbar->CurrentBlockID();
					const BlockData* selectedBlock = ctx.blockRegistry->Get(selectedBlockID);
					const bool stackHit = hit.faceIndex == 2 && selectedBlock &&
						hit.blockID == selectedBlockID && selectedBlock->layers.enabled &&
						ctx.grid->GetBlockLayers(hit.blockPos) < selectedBlock->layers.maxLayers;
					const glm::ivec3 placePos = stackHit ? hit.blockPos : hit.blockPos + kFaceOffset[hit.faceIndex];
					if(placePos.y < 513) {
						if(selectedBlockID != 0u || ctx.hotbar->SlotHasBlock(ctx.hotbar->SelectedSlot())) {
							if(ctx.physics->CanPlaceBlockAt(*ctx.player, *ctx.camera, placePos)) {
							if (ctx.fluidRegistry && ctx.fluidGrid &&
							    ctx.fluidRegistry->Get(selectedBlockID)) {
								const FluidData* fd = ctx.fluidRegistry->Get(selectedBlockID);
								ctx.fluidGrid->SetFluid(placePos.x, placePos.y, placePos.z,
								                        selectedBlockID,
								                        static_cast<uint8_t>(fd->sourceLevel),
								                        /*isSource=*/true);
							} else {
								if(ctx.grid->HasBlockAt(placePos) &&
								   ctx.grid->IncrementBlockLayers(placePos, selectedBlockID)) {
									handModel_.TriggerSwing();
									return;
								}
								if(ctx.grid->HasBlockAt(placePos)) {
									handModel_.TriggerSwing();
									return;
								}
								uint8_t rotation = 0;
								if(const BlockData* bd = ctx.blockRegistry->Get(selectedBlockID); bd && bd->canRotate.any()) {
									// hit.faceIndex: 0=+X, 1=-X, 2=+Y, 3=-Y, 4=+Z, 5=-Z
									// rotation (upDir): 0=+Y(upright), 1=-Y(flip), 2=+X(tilt R), 3=-X(tilt L), 4=+Z(tilt fwd), 5=-Z(tilt back)
									switch(hit.faceIndex) {
										case 0: rotation = bd->canRotate.z ? 2u : 0u; break;
										case 1: rotation = bd->canRotate.z ? 3u : 0u; break;
										case 2: rotation = 0u; break;
										case 3: rotation = (bd->canRotate.x || bd->canRotate.z) ? 1u : 0u; break;
										case 4: rotation = bd->canRotate.x ? 4u : 0u; break;
										case 5: rotation = bd->canRotate.x ? 5u : 0u; break;
										default: break;
									}
								}
								uint8_t layers = 0;
								if(selectedBlock)
									layers = selectedBlock->layers.RandomPlacedLayers();
								ctx.grid->AddBlock(placePos.x, placePos.y, placePos.z, selectedBlockID, rotation, layers);
							}
							handModel_.TriggerSwing();
							}
						}
					}
				}
			}
		}

		if(event.type == SDL_EVENT_MOUSE_WHEEL) {
			if(event.wheel.y > 0)      { ctx.hotbar->SelectPrev(); }
			else if(event.wheel.y < 0) { ctx.hotbar->SelectNext(); }
		}

		if(event.type == SDL_EVENT_MOUSE_MOTION) {
			mouseDeltaX += event.motion.xrel;
			mouseDeltaY += event.motion.yrel;
		}
	}
}

bool WorldSession::Frame(double dt, int displayedFps, int winW, int winH, AppContext& ctx, FrameTimings* timings) {
	Uint64 phaseStart = timings ? SDL_GetPerformanceCounter() : 0;
	const double timingScale = timings ? 1000.0 / SDL_GetPerformanceFrequency() : 0.0;
	const auto record = [&](double FrameTimings::*field) {
		if(!timings) return;
		const Uint64 now = SDL_GetPerformanceCounter();
		timings->*field = (now - phaseStart) * timingScale;
		phaseStart = now;
	};
	if(ctx.gameState == GameState::PLAYING && !debugCli_.isOpen) {
		ctx.camera->UpdateFromMouseDelta(mouseDeltaX, mouseDeltaY);
	}
	mouseDeltaX = 0.0f;
	mouseDeltaY = 0.0f;

	const bool* const keys       = SDL_GetKeyboardState(nullptr);
	if(!ctx.keybinds->crawl_toggle.isSequence) {
		const bool crawlCombo = ChordHeld(keys, ctx.keybinds->crawl_toggle);
		crawlToggleThisFrame  = crawlCombo && !prevCrawlComboDown;
		prevCrawlComboDown    = crawlCombo;
	} else {
		prevCrawlComboDown = false;
		
	}

	if(ctx.gameState == GameState::PLAYING) {
		glm::vec3 forward = ctx.camera->Forward();
		forward.y = 0.0f;
		forward   = glm::normalize(forward);
		const glm::vec3 right = glm::cross(forward, glm::vec3(0.0f, 1.0f, 0.0f));

		const bool cliOpen = debugCli_.isOpen;
		glm::vec3 moveDir(0.0f);
		if(!cliOpen && ChordHeld(keys, ctx.keybinds->move_forward)) moveDir += forward;
		if(!cliOpen && ChordHeld(keys, ctx.keybinds->move_back))    moveDir -= forward;
		if(!cliOpen && ChordHeld(keys, ctx.keybinds->move_right))   moveDir += right;
		if(!cliOpen && ChordHeld(keys, ctx.keybinds->move_left))    moveDir -= right;
		if(glm::length2(moveDir) > 0.0000001f) moveDir = glm::normalize(moveDir);

		const bool crouchHeld = !cliOpen && ChordHeld(keys, ctx.keybinds->crouch);
		const bool movingForward = !cliOpen && ChordHeld(keys, ctx.keybinds->move_forward);
		const bool anyMovement = glm::length2(moveDir) > 0.0000001f;

		if (!ctx.toggleSprint) {
			isSprinting_ = ChordHeld(keys, ctx.keybinds->sprint) && movingForward && !crouchHeld;
		} else {
			if (crouchHeld || !anyMovement) {
				isSprinting_ = false;
			}
		}

		UpdateFluidState(ctx, isSprinting_);

		float speedMultiplier = (isSprinting_ && !crouchHeld) ? ctx.physicsConstants->sprintMultiplier : 1.0f;
		if (ctx.player->fluidState == Physics::FluidState::WADING) {
			speedMultiplier = ctx.physicsConstants->wadingSpeedMultiplier;
		} else if (ctx.player->fluidState == Physics::FluidState::SWIMMING) {
			speedMultiplier = ctx.physicsConstants->swimmingSpeedMultiplier;
		}
		const glm::vec3 desiredHV = moveDir * ctx.physicsConstants->moveSpeed * speedMultiplier;

		if(ctx.isStructureSession && isFlying) {
			const bool flyUp   = !cliOpen && ChordHeld(keys, ctx.keybinds->jump);
			const bool flyDown = !cliOpen && ChordHeld(keys, ctx.keybinds->crouch);
			float vertVel = 0.0f;
			if(flyUp && !flyDown)      vertVel =  ctx.physicsConstants->moveSpeed;
			else if(flyDown && !flyUp) vertVel = -ctx.physicsConstants->moveSpeed;
			ctx.physics->StepEntityFlying(
				*ctx.player,
				static_cast<float>(dt),
				glm::vec3(desiredHV.x, vertVel, desiredHV.z)
			);
		} else {
			ctx.physics->StepEntityEuler(
				*ctx.player,
				static_cast<float>(dt),
				desiredHV,
				!cliOpen && ChordHeld(keys, ctx.keybinds->jump),
				crouchHeld,
				crawlToggleThisFrame,
				*ctx.physicsConstants
			);
		}
		crawlToggleThisFrame = false;
		ctx.physics->StepBlockGravity(static_cast<float>(dt));
		TerrainGen::Params growthParams;
		growthParams.seed = ctx.currentWorldHeader.seed;
		if(ctx.currentWorldHeader.worldType == WorldFile::WorldType::SingleBiome)
			growthParams.forceBiome = ctx.currentWorldHeader.singleBiome;
		if(ctx.currentWorldHeader.worldType == WorldFile::WorldType::Superflat)
			growthParams.superflatLayers = ctx.currentWorldHeader.superflatLayers;
		ctx.physics->StepBlockUpdates(static_cast<float>(dt), [&](glm::ivec3 pos) {
			return TerrainGen::GetBiomeAt(static_cast<float>(pos.x), static_cast<float>(pos.z),
			                              ctx.biomeRegistry, growthParams);
		});
		ctx.physics->UpdateFallingBlocks(static_cast<float>(dt));
		ctx.physics->ForceEntityUpIfInsideBlock(*ctx.player);
		UpdateFluidState(ctx, isSprinting_);

		temperatureTickAccum_ += dt;
		constexpr double kTemperatureTickInterval = 1.0;
		if(temperatureTickAccum_ >= kTemperatureTickInterval) {
			temperatureTickAccum_ -= kTemperatureTickInterval;
			StepTemperatureTransforms(kTemperatureTickInterval, ctx);
		}

		if (ctx.fluidGrid && ctx.fluidRegistry && !ctx.fluidRegistry->Fluids().empty()) {
			fluidTickAccum_ += dt;
			constexpr double kFluidTickInterval = 0.25;
			if (fluidTickAccum_ >= kFluidTickInterval) {
				fluidTickAccum_ -= kFluidTickInterval;
				ctx.fluidGrid->Tick(
					[&](glm::ivec3 pos) { return ctx.grid->HasBlockAt(pos); },
					[&](glm::ivec3 pos) { return ctx.grid->GetBlockID(pos); },
					[&](glm::ivec3 pos, uint32_t blockID) {
						const BlockData* block = ctx.blockRegistry->Get(blockID);
						if(!ctx.grid->AddBlock(pos.x, pos.y, pos.z, blockID, 0,
						                       block ? block->layers.RandomPlacedLayers() : 0))
							std::fprintf(stderr, "Failed to place interaction block at (%d, %d, %d).\n", pos.x, pos.y, pos.z);
						ctx.fluidGrid->RemoveFluid(pos.x, pos.y, pos.z);
					},
					*ctx.blockRegistry,
					[&](glm::ivec3 pos) {
						TerrainGen::Params params;
						params.seed = ctx.currentWorldHeader.seed;
						if(ctx.currentWorldHeader.worldType == WorldFile::WorldType::SingleBiome)
							params.forceBiome = ctx.currentWorldHeader.singleBiome;
						return TerrainGen::SampleTemperature(
							static_cast<float>(pos.x), static_cast<float>(pos.z), params);
					},
					kFluidTickInterval, true
				);
			}
		}

		if (ctx.player->position.y < -16.0f) {
			float safeY = 2.0f;
			if (ctx.currentWorldHeader.worldType == WorldFile::WorldType::Superflat) {
				int surfY = 0;
				for (const auto& layer : ctx.currentWorldHeader.superflatLayers)
					surfY += layer.thickness;
				safeY = static_cast<float>(surfY) + 2.0f;
			} else {
				TerrainGen::Params spawnParams;
				spawnParams.seed = ctx.currentSeed;
				safeY = static_cast<float>(
					TerrainGen::SampleSurfaceY(0.5f, 0.5f, spawnParams)) + 2.0f;
			}
			ctx.physics->teleportTo(*ctx.player, {0.5f, safeY, 0.5f}, ctx.camera);
		}

		ctx.camera->position = ctx.player->position;
	}

	if(ctx.gameState != GameState::PLAYING || debugCli_.isOpen)
		handModel_.CancelAnimationInput();
	ctx.grid->UpdateBlockAnimations(static_cast<float>(dt));
	handModel_.Update(static_cast<float>(dt));

	const bool sprinting = isSprinting_;
	playerModel_.UpdateAnimation(*ctx.player, static_cast<float>(dt), sprinting);
	const auto& fallingBlocks = ctx.physics->GetFallingBlocks();
	bool fallingChanged = fallingVisual_.size() != fallingBlocks.size();
	for(std::size_t i = 0; !fallingChanged && i < fallingBlocks.size(); ++i) {
		fallingChanged = fallingVisual_[i].pos != fallingBlocks[i].pos ||
		                 fallingVisual_[i].blockID != fallingBlocks[i].blockID ||
		                 fallingVisual_[i].layers != fallingBlocks[i].layers;
	}
	if(fallingChanged) {
		++fallingShadowRevision_;
		fallingVisual_.clear();
		fallingVisual_.reserve(fallingBlocks.size());
		for(const Physics::FallingBlock& fb : fallingBlocks)
			fallingVisual_.push_back({fb.pos, fb.blockID, fb.layers});
	}
	if(ctx.gameState == GameState::PLAYING) {
		Physics::Entity shadowPlayer = *ctx.player;
		shadowPlayer.position.y += 0.08f;
		playerModel_.PrepareShadow(shadowPlayer, ctx.camera->Forward(), !thirdPersonView);
	}

	if (ctx.hotbar->SlotHasBlock(ctx.hotbar->SelectedSlot())) {
		const uint32_t heldID = ctx.hotbar->CurrentBlockID();
		const FluidData* heldFluid = ctx.fluidRegistry ? ctx.fluidRegistry->Get(heldID) : nullptr;
		if (heldFluid) {
			handModel_.SetFluid(*heldFluid, *ctx.blockAtlas);
		} else {
			handModel_.SetBlock(heldID, *ctx.blockRegistry, *ctx.blockAtlas);
		}
	} else {
		handModel_.ClearBlock();
	}

	// 3D rendering
	const float aspect       = (winH > 0) ? static_cast<float>(winW) / static_cast<float>(winH) : 1.0f;
	const glm::mat4 proj     = glm::perspective(glm::radians(60.0f), aspect, 0.1f, 200.0f);
	glm::mat4 view = ctx.camera->View();
	if(thirdPersonView) {
		const glm::vec3 lookAtPos = ctx.player->position + glm::vec3(0.0f, ctx.player->eyeFromFeet - 1.0f, 0.0f);
		const float desiredDist = 4.0f;
		const glm::vec3 camDir = -ctx.camera->Forward();
		const glm::vec3 camUp = glm::vec3(0.0f, 1.0f, 0.0f);
		glm::vec3 desiredCamPos = lookAtPos + camDir * desiredDist + glm::vec3(0.0f, 0.7f, 0.0f);

		glm::vec3 rayStart = lookAtPos;
		glm::vec3 rayEnd = desiredCamPos;
		glm::vec3 rayDir = glm::normalize(rayEnd - rayStart);
		float rayLen = glm::length(rayEnd - rayStart);
		float closestHit = rayLen;
		for(float t = 0.2f; t < rayLen; t += 0.2f) {
			glm::vec3 probe = rayStart + rayDir * t;
			glm::ivec3 probeBlock = glm::floor(probe);
			if(ctx.grid->HasBlockAt(probeBlock)) {
				closestHit = t - 0.1f;
				break;
			}
		}
		glm::vec3 camPos = rayStart + rayDir * closestHit;
		view = glm::lookAt(camPos, lookAtPos, camUp);
	}

	const glm::mat4 lightSpaceMatrix = BuildLightSpaceMatrix(ctx);
	record(&FrameTimings::simulation);
	ctx.grid->BeginFrame(*ctx.blockAtlas);
	record(&FrameTimings::meshes);
	if (ctx.fluidGrid) {
		ctx.fluidGrid->SyncBlockChanges(*ctx.grid);
		ctx.fluidGrid->BeginFrame();
	}
	record(&FrameTimings::fluids);
	RenderShadowPass(ctx, lightSpaceMatrix, winW, winH);
	record(&FrameTimings::sunShadows);
	if(followingLight_ != 0) {
		PointLight light = lighting.Get(followingLight_);
		light.position = ctx.player->position;
		lighting.Update(followingLight_, light);
	}
	const glm::vec3 viewPosition = glm::vec3(glm::inverse(view)[3]);
	std::vector<BlockLighting::MovingBlock> movingLights;
	movingLights.reserve(fallingVisual_.size());
	for(const Grid::FloatBlock& block : fallingVisual_)
		movingLights.push_back({block.blockID, glm::translate(glm::mat4(1.0f), block.pos)});
	std::optional<BlockLighting::MovingBlock> heldLight;
	if(const BlockData* block = handModel_.HeldBlock(); block && block->emitsLight)
		heldLight = BlockLighting::MovingBlock{block->blockID, handModel_.HeldLightWorldModel(ctx.camera->View())};
	blockLighting_.Update(*ctx.grid, *ctx.blockRegistry, movingLights, heldLight, dt);
	const LightingFrame lightFrame = blockLighting_.BuildFrame(lighting, viewPosition);
	record(&FrameTimings::lights);
	UpdateSkylight(ctx);
	record(&FrameTimings::skylight);
	if(!lightFrame.points.empty()) {
		bool needsShadows = false;
		for(const LightEntry& entry : lightFrame.points)
			needsShadows |= entry.light.castsShadows;
		if(needsShadows && (shadowShader_.Program() == 0 || shadowSkinShader_.Program() == 0))
			throw std::runtime_error("Movable-light shadows require loaded shadow shaders.");
		std::vector<Grid::ShadowMeshBounds> shadowChanges;
		std::optional<bool> shadowHistoryAvailable;
		lightingRenderer_.RenderCachedShadows(lightFrame,
			{ctx.grid->ShadowMeshRevision(), ctx.blockRegistry->Revision(), ctx.blockAtlas->Revision()},
			{playerModel_.ShadowRevision(), fallingShadowRevision_, ctx.gameState == GameState::PLAYING},
			[&](const glm::mat4& matrix) { DrawStaticShadowGeometry(ctx, matrix); },
			[&](const glm::mat4& matrix) { DrawDynamicShadowGeometry(ctx, matrix); },
			[&](const PointLight& light) {
				const float range = light.shadowRange > 0.0f ? light.shadowRange : light.range;
				for(const Grid::FloatBlock& block : fallingVisual_) {
					const glm::vec3 nearest = glm::clamp(light.position,
						block.pos - glm::vec3(0.5f), block.pos + glm::vec3(0.5f));
					if(glm::length2(nearest - light.position) <= range * range) return true;
				}
				return (ctx.gameState == GameState::PLAYING &&
				        playerModel_.ShadowMayIntersect(light.position,
				            range));
			},
			[&](const PointLight& light, ShadowGeometryVersion previous) {
				if(!shadowHistoryAvailable)
					shadowHistoryAvailable = ctx.grid->ShadowMeshChangesSince(previous.grid, shadowChanges);
				if(!*shadowHistoryAvailable) return true;
				const float range = light.shadowRange > 0.0f ? light.shadowRange : light.range;
				for(const Grid::ShadowMeshBounds& bounds : shadowChanges) {
					const glm::vec3 nearest = glm::clamp(light.position,
						bounds.min - glm::vec3(1.0f), bounds.max + glm::vec3(1.0f));
					if(glm::length2(nearest - light.position) <= range * range) return true;
				}
				return false;
			});
	}
	record(&FrameTimings::pointShadows);
	wglActiveTexture(GL_TEXTURE1);
	glBindTexture(GL_TEXTURE_2D, shadowDepthTexture_);
	wglActiveTexture(GL_TEXTURE0);

	lightingRenderer_.Apply(*ctx.defaultShader, lightFrame);

	// Draw the third-person model before transparent fluids so submerged
	// geometry is visibly covered by the fluid surface.
	if(ctx.gameState == GameState::PLAYING && thirdPersonView) {
		static bool loggedThirdPersonDrawCall = false;
		if(!loggedThirdPersonDrawCall) {
			std::fprintf(stderr, "WorldSession: third-person player draw path reached.\n");
			loggedThirdPersonDrawCall = true;
		}
		playerModel_.Draw(
			skinShader_,
			proj,
			view,
			lightSpaceMatrix,
			*ctx.player,
			ctx.camera->Forward(),
			false,
			&lightingRenderer_,
			&lightFrame
		);
	}

	if(!(debugView && debugWireframeOnly)) {
		TransparentRenderQueue transparentQueue;
		ctx.grid->Draw(*ctx.defaultShader, *ctx.blockAtlas, proj, view, lightSpaceMatrix, &transparentQueue,
		               &lightingRenderer_, &lightFrame);

		ctx.grid->DrawFloatBlocks(fallingVisual_, *ctx.defaultShader, *ctx.blockAtlas, proj, view, lightSpaceMatrix);

		if (ctx.fluidGrid && fluidShader_.Program() != 0) {
			static int sFluidDbgFrames = 0;
			if (++sFluidDbgFrames <= 3) {
				std::fprintf(stderr, "[FluidDebug] Player pos: (%.2f, %.2f, %.2f) | proj far=200\n",
					ctx.player->position.x, ctx.player->position.y, ctx.player->position.z);
			}
			lightingRenderer_.Apply(fluidShader_, lightFrame);
			fluidShader_.SetFloat("uFluidAlpha", 0.82f);
			fluidShader_.SetInt("uShadowMap", 1);
			ctx.fluidGrid->Draw(fluidShader_, *ctx.blockAtlas, proj, view, lightSpaceMatrix,
			                    [&](glm::ivec3 pos) { return ctx.grid->OccludesFluidAt(pos, *ctx.blockAtlas); },
			                    &transparentQueue);
		}
		transparentQueue.Draw(*ctx.blockAtlas, proj, view);
	}

	
	// Draw first-person hand model
	if (ctx.gameState == GameState::PLAYING && showGameplayUi && !thirdPersonView) {
		glClear(GL_DEPTH_BUFFER_BIT);
		handModel_.Draw(*ctx.defaultShader, skinShader_, *ctx.blockAtlas, winW, winH,
		                ctx.camera->View(), &lightingRenderer_, &lightFrame, lightSpaceMatrix);
	}

	glClear(GL_DEPTH_BUFFER_BIT);

	// ImGui overlay
	record(&FrameTimings::draw);
	ctx.debugOverlay->NewFrame();

	bool returnedToMenu = false;

	if(ctx.gameState == GameState::PLAYING) {
		if(showGameplayUi && debugView) {
			if(debugWireframe || debugWireframeOnly) {
				ctx.grid->DrawWireframe(*ctx.wireframeShader, proj, view);
			}
			if(debugLookedAtBlock) { ctx.grid->DrawLookedAtBlock(*ctx.wireframeShader, *ctx.camera, proj, view); }
			if(debugLookedAtFace)  { ctx.grid->DrawLookedAtFace(*ctx.wireframeShader, *ctx.camera, proj, view); }

			ImGui::SetNextWindowPos(ImVec2{10.0f, 10.0f}, ImGuiCond_Always);
			ImGui::SetNextWindowBgAlpha(0.6f);
			ImGui::Begin("Debug", nullptr,
				ImGuiWindowFlags_NoDecoration       |
				ImGuiWindowFlags_AlwaysAutoResize   |
				ImGuiWindowFlags_NoSavedSettings    |
				ImGuiWindowFlags_NoFocusOnAppearing |
				ImGuiWindowFlags_NoNav              |
				ImGuiWindowFlags_NoMove);

			ImGui::Text("FPS: %d", displayedFps);
			ImGui::Separator();
			ImGui::Text("Seed: %lld", (long long)ctx.currentSeed);
			{
				std::string biomeStr;
				if (!ctx.currentWorldHeader.superflatLayers.empty()) {
					biomeStr = "none";
				} else {
					TerrainGen::Params bp;
					bp.seed = ctx.currentSeed;
					if (ctx.currentWorldHeader.worldType == WorldFile::WorldType::SingleBiome)
						bp.forceBiome = ctx.currentWorldHeader.singleBiome;
					biomeStr = TerrainGen::GetBiomeAt(
						ctx.player->position.x, ctx.player->position.z,
						ctx.biomeRegistry, bp);
					const BiomeData* bd = ctx.biomeRegistry
						? ctx.biomeRegistry->GetById(biomeStr) : nullptr;
					if (bd) biomeStr = bd->displayName;
				}
				ImGui::Text("Biome: %s", biomeStr.c_str());
			}
			{
				TerrainGen::Params bp;
				bp.seed = ctx.currentSeed;
				if (ctx.currentWorldHeader.worldType == WorldFile::WorldType::SingleBiome)
					bp.forceBiome = ctx.currentWorldHeader.singleBiome;
				if (ctx.currentWorldHeader.superflatLayers.empty()) {
					const float temperature = TerrainGen::SampleTemperature(
						ctx.player->position.x, ctx.player->position.z, bp);
					const int surfaceElevation = TerrainGen::SampleSurfaceY(
						ctx.player->position.x, ctx.player->position.z, bp);
					ImGui::Text("Temperature: %.3f", temperature);
					ImGui::Text("Elevation: %d", surfaceElevation);
				} else {
					ImGui::TextDisabled("Temperature: N/A");
					ImGui::TextDisabled("Elevation: N/A");
				}
			}
			ImGui::Separator();
			ImGui::Text("Position: %.2f  %.2f  %.2f",
				ctx.player->position.x, ctx.player->position.y, ctx.player->position.z);

			if(debugLookedAtData) {
				const Grid::LookedAtResult hit = ctx.grid->QueryLookedAt(*ctx.camera);
				ImGui::Separator();
				if(hit.hit) {
					const char* const blockName = (hit.blockData != nullptr) ? hit.blockData->name.c_str() : "UNKNOWN";
					ImGui::Text("Block Pos: [%d, %d, %d]", hit.blockPos.x, hit.blockPos.y, hit.blockPos.z);
					ImGui::Text("Face:      %d", hit.faceIndex);
					ImGui::Text("Name:      %s", blockName);
					ImGui::Text("ID:        %u", static_cast<unsigned int>(hit.blockID));
				} else {
					ImGui::TextDisabled("No block in view");
				}
			}

			if(debugStance) {
				ImGui::Separator();
				ImGui::Text("Stance: %s", ctx.player->getPosture());
				ImGui::Text("Fluid State: %s", ctx.player->getFluidState());
			}

			if(debugVelocity) {
				ImGui::Separator();
				ImGui::Text("Velocity: %.3f  %.3f  %.3f",
					ctx.player->velocity.x, ctx.player->velocity.y, ctx.player->velocity.z);
			}

			ImGui::End();
		}
		if(showGameplayUi) {
			ctx.hotbar->Draw(*ctx.blockRegistry, ctx.fluidRegistry, winW, winH);
		}

	} else if(ctx.gameState == GameState::PAUSE_MENU) {
		bool wantResume   = false;
		bool wantSaveQuit = false;
		bool wantSettings = false;
		DrawPauseMenu(wantSaveQuit, wantResume, wantSettings, winW, winH);
		DrawLightingEditor(ctx, winW);

		if(wantResume) {
			ctx.gameState = GameState::PLAYING;
			SDL_SetWindowRelativeMouseMode(ctx.window, true);
		}
		if(wantSettings) {
			ctx.menuSession->settingsPage        = SettingsPage::MAIN;
			ctx.menuSession->listeningKeybindIdx = -1;
			ctx.menuSession->editedKeybinds      = *ctx.keybinds;
			ctx.menuSession->settingsReturnState = GameState::PAUSE_MENU;
			ctx.gameState = GameState::SETTINGS_MENU;
		}
		if(wantSaveQuit) {
			if(ctx.isStructureSession) {
				StructureFile::Header sh;
				sh.origin = ctx.structureOrigin;
				namespace fs = std::filesystem;
				fs::create_directories(fs::path(ctx.worldSavePath).parent_path());
				if(!StructureFile::Save(ctx.worldSavePath, sh, *ctx.grid)) {
					std::fprintf(stderr, "Warning: structure save failed for '%s'\n", ctx.worldSavePath.c_str());
				}
				ctx.isStructureSession = false;
			} else {
				ctx.currentWorldHeader.playerPos    = ctx.player->position;
				ctx.currentWorldHeader.hasPlayerPos = true;
				std::filesystem::create_directories(ctx.worldsDir);
				if(!WorldFile::Save(ctx.worldSavePath, ctx.currentWorldHeader, *ctx.grid, *ctx.fluidGrid)) {
					std::fprintf(stderr, "Warning: world save failed for '%s'\n", ctx.worldSavePath.c_str());
				}
			}
			ctx.grid->Clear();
			if (ctx.fluidGrid) ctx.fluidGrid->Clear();
			ctx.gameState  = GameState::MAIN_MENU;
			returnedToMenu = true;
		}
	}

	debugCli_.Draw(winW, winH, ctx);
	ctx.debugOverlay->Render();
	return returnedToMenu;
}

void WorldSession::DrawLightingEditor(const AppContext& ctx, int winW) {
	ImGui::SetNextWindowPos(ImVec2(static_cast<float>(winW) - 370.0f, 20.0f), ImGuiCond_FirstUseEver);
	ImGui::SetNextWindowSize(ImVec2(350.0f, 440.0f), ImGuiCond_FirstUseEver);
	if(ImGui::Begin("Lighting")) {
		ImGui::TextWrapped("Session lights (not saved). Block emitters illuminate the world; the nearest 16 cast shadows.");
		if(ImGui::Button("Add light at player")) {
			PointLight light;
			light.position = ctx.player->position;
			lighting.Add(light);
		}
		LightId remove = 0;
		for(const LightEntry& entry : lighting.Lights()) {
			const std::string label = "Light " + std::to_string(entry.id);
			ImGui::PushID(label.c_str());
			if(ImGui::TreeNode(label.c_str())) {
				PointLight light = entry.light;
				bool changed = ImGui::Checkbox("Enabled", &light.enabled);
				changed |= ImGui::Checkbox("Cast shadows", &light.castsShadows);
				bool follow = followingLight_ == entry.id;
				if(ImGui::Checkbox("Follow player", &follow))
					followingLight_ = follow ? entry.id : 0;
				changed |= ImGui::DragFloat3("Position", &light.position.x, 0.1f);
				changed |= ImGui::ColorEdit3("Color", &light.color.x);
				changed |= ImGui::DragFloat("Intensity", &light.intensity, 0.05f, 0.0f, 10.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				changed |= ImGui::DragFloat("Range", &light.range, 0.1f, 0.1f, 100.0f, "%.2f", ImGuiSliderFlags_AlwaysClamp);
				if(changed) lighting.Update(entry.id, light);
				if(ImGui::Button("Remove")) remove = entry.id;
				ImGui::TreePop();
			}
			ImGui::PopID();
		}
		if(remove != 0) {
			lighting.Remove(remove);
			if(followingLight_ == remove) followingLight_ = 0;
		}
	}
	ImGui::End();
}