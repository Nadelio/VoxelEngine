// c/c++ stdlib 
#include <cstdio>
#include <algorithm>
#include <string>
#include <memory>
#include <array>
#include <vector>
#include <cstring>
#include <filesystem>
#include <type_traits>

// sdl
#include <SDL3/SDL.h>
#include <SDL3/SDL_opengl.h>

// imgui
#include <imgui.h>

// engine
#include "AtlasTexture.hpp"
#include "BlockRegistry.hpp"
#include "Camera.hpp"
#include "DebugOverlay.hpp"
#include "FluidGrid.hpp"
#include "FluidRegistry.hpp"
#include "Grid.hpp"
#include "Hotbar.hpp"
#include "Keybinds.hpp"
#include "Physics.hpp"
#include "PhysicsConstants.hpp"
#include "RegistryValidation.hpp"
#include "Shader.hpp"
#include "WorldFile.hpp"
#include "AppContext.hpp"
#include "AssetLoader.hpp"
#include "MenuSession.hpp"
#include "WorldSession.hpp"

using namespace std::literals::string_view_literals;
namespace {
	std::string ResolveAssetPath(std::filesystem::path relativePath) {
		if(std::filesystem::is_regular_file(relativePath)) {
			return relativePath.string();
		}

		if(const char* const basePathRaw = SDL_GetBasePath()) {
			const std::filesystem::path basePath(basePathRaw);

			const std::array<std::filesystem::path, 3> prefixes = {
				""sv,
				"assets"sv,
				"../assets"sv,
			};

			for(const std::filesystem::path& prefix : prefixes) {
				const std::filesystem::path candidate = basePath / prefix / relativePath;
				if(std::filesystem::is_regular_file(candidate)) {
					return candidate.string();
				}
			}
		}

		return relativePath.string();
	}

	template<typename T, auto delfn>
	struct managed_ptr_helper {
		struct deleter {
			void operator()(T handle) const {
				if(handle) delfn(handle);
			}
		};
		static_assert(std::is_pointer_v<T>, "managed_ptr must manage a pointer type");
		using type = std::unique_ptr<std::remove_pointer_t<T>, deleter>;
	};
	template<typename T, auto delfn>
	using managed_ptr = typename managed_ptr_helper<T, delfn>::type;

	[[noreturn]] void quit(int code) {
		SDL_Quit();
		std::exit(code);
	}

	void ApplyWindowMode(AppContext& ctx, WindowMode mode) {
		SDL_SetWindowFullscreen(ctx.window, false);
		SDL_RestoreWindow(ctx.window);

		if(mode == WindowMode::WINDOWED) {
			SDL_SetWindowBordered(ctx.window, true);
			SDL_SetWindowResizable(ctx.window, true);
			SDL_SetWindowSize(ctx.window, ctx.windowedWidth, ctx.windowedHeight);
		} else if(mode == WindowMode::WINDOWED_FULLSCREEN) {
			SDL_SetWindowBordered(ctx.window, false);
			SDL_SetWindowResizable(ctx.window, true);
			SDL_MaximizeWindow(ctx.window);
		} else {
			SDL_SetWindowBordered(ctx.window, false);
			SDL_SetWindowResizable(ctx.window, false);
			SDL_SetWindowFullscreen(ctx.window, true);
		}
		ctx.windowMode = mode;
	}

	bool SaveScreenshotPNG(SDL_Window* window, const std::string& path) {
		int width = 0;
		int height = 0;
		SDL_GetWindowSize(window, &width, &height);
		if(width <= 0 || height <= 0) {
			return false;
		}

		SDL_Surface* surface = SDL_CreateSurface(width, height, SDL_PIXELFORMAT_RGBA32);
		if(surface == nullptr) {
			return false;
		}

		glPixelStorei(GL_PACK_ALIGNMENT, 1);
		glReadPixels(0, 0, width, height, GL_RGBA, GL_UNSIGNED_BYTE, surface->pixels);

		auto* pixels = static_cast<unsigned char*>(surface->pixels);
		const int pitch = surface->pitch;
		std::vector<unsigned char> tempRow(static_cast<std::size_t>(pitch));
		for(int y = 0; y < height / 2; ++y) {
			unsigned char* top = pixels + static_cast<std::size_t>(y) * static_cast<std::size_t>(pitch);
			unsigned char* bottom = pixels + static_cast<std::size_t>(height - 1 - y) * static_cast<std::size_t>(pitch);
			std::memcpy(tempRow.data(), top, static_cast<std::size_t>(pitch));
			std::memcpy(top, bottom, static_cast<std::size_t>(pitch));
			std::memcpy(bottom, tempRow.data(), static_cast<std::size_t>(pitch));
		}

		const bool ok = SDL_SavePNG(surface, path.c_str());
		SDL_DestroySurface(surface);
		return ok;
	}

	std::string BuildScreenshotPath() {
		std::filesystem::path screenshotsDir = "screenshots";
		if(const char* base = SDL_GetBasePath()) {
			screenshotsDir = std::filesystem::path(base) / "screenshots";
		}
		std::filesystem::create_directories(screenshotsDir);
		const std::string filename = "screenshot_" + std::to_string(SDL_GetTicks()) + ".png";
		return (screenshotsDir / filename).string();
	}
}

int main(int argc, char** argv) {
	const bool firstTorchBenchmark = argc == 2 && std::strcmp(argv[1], "--first-torch-benchmark") == 0;
	const bool torchBenchmark = firstTorchBenchmark ||
		(argc == 2 && std::strcmp(argv[1], "--torch-benchmark") == 0);
	const bool emitterBenchmark = torchBenchmark ||
		(argc == 2 && std::strcmp(argv[1], "--emitter-benchmark") == 0);
	const bool renderBenchmark = emitterBenchmark ||
		(argc == 2 && std::strcmp(argv[1], "--render-benchmark") == 0);
	// init SDL and OpenGL
	if(!SDL_Init(SDL_INIT_VIDEO)) {
		std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
		return 1;
	}

	if(!SDL_GL_SetAttribute(SDL_GL_CONTEXT_PROFILE_MASK, SDL_GL_CONTEXT_PROFILE_CORE) ||
		!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MAJOR_VERSION, 4) ||
		!SDL_GL_SetAttribute(SDL_GL_CONTEXT_MINOR_VERSION, 0) ||
		!SDL_GL_SetAttribute(SDL_GL_DOUBLEBUFFER, 1) ||
		!SDL_GL_SetAttribute(SDL_GL_DEPTH_SIZE, 24)) {
		std::fprintf(stderr, "SDL_GL_SetAttribute failed: %s\n", SDL_GetError());
		quit(1);
	}

	managed_ptr<SDL_Window*, SDL_DestroyWindow> window(
		SDL_CreateWindow("Voxel Engine", renderBenchmark ? 1920 : 1280, renderBenchmark ? 1080 : 720,
		                 SDL_WINDOW_OPENGL | (renderBenchmark ? SDL_WINDOW_HIDDEN : SDL_WINDOW_RESIZABLE)));
	if(!window) {
		std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
		quit(1);
	}

	managed_ptr<SDL_GLContext, SDL_GL_DestroyContext> glContext{
		SDL_GL_CreateContext(window.get())};
	if(!glContext) {
		std::fprintf(stderr, "SDL_GL_CreateContext failed: %s\n", SDL_GetError());
		quit(1);
	}

	if(!SDL_GL_SetSwapInterval(renderBenchmark ? 0 : 1)) {
		if(renderBenchmark) {
			std::fprintf(stderr, "Benchmark requires disabling vsync: %s\n", SDL_GetError());
			return 1;
		}
		std::fprintf(stderr, "Warning: could not enable VSync: %s\n", SDL_GetError());
	}

	// grab  all the assets
	const std::string vertShaderPath          = ResolveAssetPath("assets/shaders/voxel.vert"sv);
	const std::string fragShaderPath          = ResolveAssetPath("assets/shaders/voxel.frag"sv);
	const std::string wireframeVertShaderPath = ResolveAssetPath("assets/shaders/wireframe.vert"sv);
	const std::string wireframeFragShaderPath = ResolveAssetPath("assets/shaders/wireframe.frag"sv);
	const std::string blockAtlasPNGPath       = ResolveAssetPath("assets/textures/block_atlas.png"sv);
	const std::string itemAtlasPNGPath        = ResolveAssetPath("assets/textures/item_atlas.png"sv);
	const std::string defaultSkinPath         = ResolveAssetPath("assets/textures/skins/Debug.png"sv);
	const std::string physicsConstantsPath    = ResolveAssetPath("assets/data/physics_constants.data"sv);
	const std::string blocksDataPath          = ResolveAssetPath("assets/data/blocks.data"sv);
	const std::string keybindsDataPath        = ResolveAssetPath("assets/data/keybinds.data"sv);
	const std::string biomesDataPath          = ResolveAssetPath("assets/data/biomes.data"sv);

	// init default shader
	Shader defaultShader;
	if(!defaultShader.LoadFromFiles(vertShaderPath, fragShaderPath)) {
		std::fprintf(stderr, "Tried vertex shader at: %s\n", vertShaderPath.c_str());
		std::fprintf(stderr, "Tried fragment shader at: %s\n", fragShaderPath.c_str());
		std::fprintf(stderr, "Shader load failed.\n");
		quit(1);
	}

	// init wireframe shader
	Shader wireframeShader;
	if(!wireframeShader.LoadFromFiles(wireframeVertShaderPath, wireframeFragShaderPath)) {
		std::fprintf(stderr, "Tried wireframe vertex shader at: %s\n", wireframeVertShaderPath.c_str());
		std::fprintf(stderr, "Tried wireframe fragment shader at: %s\n", wireframeFragShaderPath.c_str());
		std::fprintf(stderr, "Wireframe shader load failed.\n");
		quit(1);
	}

	// init block atlas
	AtlasTexture blockAtlas;
	if(!blockAtlas.LoadFromFile(blockAtlasPNGPath)) {
		std::fprintf(stderr, "Tried block atlas PNG at: %s\n", blockAtlasPNGPath.c_str());
		std::fprintf(stderr, "Block atlas load failed. Add assets/textures/block_atlas.png.\n");
		quit(1);
	}

	// init item atlas (currently unused)
	AtlasTexture itemAtlas;
	if(!itemAtlas.LoadFromFile(itemAtlasPNGPath)) {
		std::fprintf(stderr, "Tried item atlas PNG at: %s\n", itemAtlasPNGPath.c_str());
		std::fprintf(stderr, "Item atlas load failed. Add assets/textures/item_atlas.png.\n");
		quit(1);
	}

	// init Dear ImGui debug overlay
	DebugOverlay debugOverlay;
	if(!debugOverlay.Initialize(window.get(), glContext.get())) {
		std::fprintf(stderr, "DebugOverlay (ImGui) initialization failed.\n");
		quit(1);
	}
	if(renderBenchmark) ImGui::GetIO().IniFilename = nullptr;
	const ImGuiStyle imguiDefaultStyle = ImGui::GetStyle(); // snapshot clean defaults for scaling

	// init hotbar
	Hotbar hotbar;

	// load physics constants (use defaults if file not present)
	PhysicsConstants physicsConstants;
	if(!LoadPhysicsConstants(physicsConstantsPath, physicsConstants)) {
		std::fprintf(stderr, "Warning: could not load '%s', using defaults.\n", physicsConstantsPath.c_str());
	}

	// load keybinds (use defaults if file not present)
	Keybinds keybinds;
	if(!LoadKeybinds(keybindsDataPath, keybinds)) {
		std::fprintf(stderr, "Warning: could not load '%s', using defaults.\n", keybindsDataPath.c_str());
	}

	// load biome registry
	BiomeRegistry biomeRegistry;
	const bool biomesLoaded = LoadBiomes(biomesDataPath, biomeRegistry);
	if(!biomesLoaded) {
		std::fprintf(stderr, "Warning: could not load '%s', using no biomes.\n", biomesDataPath.c_str());
	}

	// init block registry from blocks.data
	BlockRegistry blockRegistry;
	if(!LoadBlocks(blocksDataPath, &blockAtlas, blockRegistry)) {
		std::fprintf(stderr, "Tried blocks.data at: %s\n", blocksDataPath.c_str());
		std::fprintf(stderr, "Block data load failed.\n");
		quit(1);
	}

	// init fluid registry from fluids.data (optional – missing file is a warning)
	const std::string fluidsDataPath = ResolveAssetPath("assets/data/fluids.data"sv);
	FluidRegistry fluidRegistry;
	const bool fluidsLoaded = LoadFluids(fluidsDataPath, &blockAtlas, fluidRegistry, blockRegistry.AbsoluteIDCount());
	if(!fluidsLoaded) {
		std::fprintf(stderr, "Warning: could not load '%s', no fluids registered.\n", fluidsDataPath.c_str());
	}
	WarnRegistryReferences(blockRegistry, biomesLoaded ? &biomeRegistry : nullptr,
	                       fluidsLoaded ? &fluidRegistry : nullptr);

	// get world dir
	const std::string worldsDir = [&]() -> std::string {
		const std::string rel = "worlds/";
		if(const char* base = SDL_GetBasePath())
			return std::string(base) + rel;
		return rel;
	}();

	// init grid
	Grid grid(&blockRegistry);

	// init fluid grid
	FluidGrid fluidGrid(&fluidRegistry);

	glEnable(GL_DEPTH_TEST);
	glEnable(GL_CULL_FACE);

	// initialize player (dimensions from physics constants)
	Physics::Entity player;
	player.radius = 0.30f;
	player.height = physicsConstants.standHeight;
	player.eyeFromFeet = physicsConstants.standEyeFromFeet;

	// runtime variables
	Camera camera;
	Physics physics(grid, blockRegistry,
	                (std::filesystem::path(blocksDataPath).parent_path() / "structures").string());
	physics.SetConstants(physicsConstants);

	// init global context
	AppContext ctx;
	ctx.window = window.get();
	ctx.defaultShader = &defaultShader;
	ctx.wireframeShader = &wireframeShader;
	ctx.blockAtlas = &blockAtlas;
	ctx.itemAtlas  = &itemAtlas;
	ctx.blockRegistry = &blockRegistry;
	ctx.fluidRegistry = &fluidRegistry;
	ctx.fluidGrid     = &fluidGrid;
	ctx.grid = &grid;
	ctx.physics = &physics;
	ctx.physicsConstants = &physicsConstants;
	ctx.camera = &camera;
	ctx.player = &player;
	ctx.hotbar = &hotbar;
	ctx.keybinds = &keybinds;
	ctx.debugOverlay = &debugOverlay;
	ctx.biomeRegistry = &biomeRegistry;
	ctx.worldsDir = worldsDir;
	ctx.blocksDataPath = blocksDataPath;
	ctx.fluidsDataPath = fluidsDataPath;
	ctx.physicsConstantsPath = physicsConstantsPath;
	ctx.keybindsDataPath = keybindsDataPath;
	ctx.selectedSkinPath = defaultSkinPath;
	ctx.selectedSkinName = "Debug";
	SDL_GetWindowSize(ctx.window, &ctx.windowedWidth, &ctx.windowedHeight);
	if(!renderBenchmark) ApplyWindowMode(ctx, WindowMode::WINDOWED_FULLSCREEN);

	// init handlers
	WorldSession worldSession;
	MenuSession  menuSession;
	ctx.menuSession = &menuSession;
	uint32_t benchmarkEmitterID = 0, benchmarkStoneID = 0;
	int benchmarkPlacementY = 260;

	if(renderBenchmark) {
		int pixelWidth = 0, pixelHeight = 0;
		if(!SDL_GetWindowSizeInPixels(window.get(), &pixelWidth, &pixelHeight) ||
		   pixelWidth != 1920 || pixelHeight != 1080) {
			std::fprintf(stderr, "Benchmark requires a 1920x1080 drawable, got %dx%d.\n",
			             pixelWidth, pixelHeight);
			return 1;
		}
		TerrainGen::Params params;
		params.seed = 12345;
		params.structuresDir = (std::filesystem::path(blocksDataPath).parent_path() / "structures").string();
		const Uint64 generationStart = SDL_GetPerformanceCounter();
		TerrainGen::Generate(grid, blockRegistry, &biomeRegistry, params);
		TerrainGen::GenerateFluids(fluidGrid, grid, blockRegistry, fluidRegistry, &biomeRegistry, params);
		if(emitterBenchmark) {
			const BlockData* stone = blockRegistry.GetByName("STONE");
			if(!stone) {
				std::fprintf(stderr, "Emitter benchmark requires STONE.\n");
				return 1;
			}
			benchmarkStoneID = stone->blockID;
			const BlockData* source = torchBenchmark ? blockRegistry.GetByName("TORCH") : stone;
			if(!source) {
				std::fprintf(stderr, "Torch benchmark requires TORCH.\n");
				return 1;
			}
			BlockData emitter = *source;
			benchmarkEmitterID = blockRegistry.AbsoluteIDCount() +
				static_cast<uint32_t>(fluidRegistry.Fluids().size());
			emitter.blockID = benchmarkEmitterID;
			emitter.name = "BENCHMARK_EMITTER";
			if(!torchBenchmark) emitter.emitsLight = BlockLightEmission{};
			if(!blockRegistry.Register(emitter)) {
				std::fprintf(stderr, "Could not register benchmark emitter.\n");
				return 1;
			}
			if(!firstTorchBenchmark) {
				for(int x : {-24, -8, 8, 24})
					for(int z : {-16, 16}) {
						int y = 260;
						while(grid.HasBlockAt({x, y, z})) ++y;
						if(!grid.AddBlock(x, y, z, benchmarkEmitterID)) {
							std::fprintf(stderr, "Could not place initial benchmark emitter.\n");
							return 1;
						}
					}
			}
			while(grid.HasBlockAt({0, benchmarkPlacementY, 0}) ||
			      grid.HasBlockAt({1, benchmarkPlacementY, 0}) ||
			      grid.HasBlockAt({2, benchmarkPlacementY, 0}))
				++benchmarkPlacementY;
		}
		WorldFile::Header header;
		header.seed = params.seed;
		const Uint64 entryStart = SDL_GetPerformanceCounter();
		worldSession.Enter(ctx, header, "benchmark-unsaved.world", false);
		std::fprintf(stderr, "Benchmark loading: generation %.2f ms, world entry %.2f ms\n",
			1000.0 * static_cast<double>(entryStart - generationStart) / SDL_GetPerformanceFrequency(),
			1000.0 * static_cast<double>(SDL_GetPerformanceCounter() - entryStart) / SDL_GetPerformanceFrequency());
		ctx.gameState = emitterBenchmark ? GameState::PAUSE_MENU : GameState::PLAYING;
		for(int x = 0; !emitterBenchmark && x < 8; ++x) {
			for(int z = 0; z < 8; ++z) {
				PointLight light;
				light.position = {static_cast<float>(x * 4 - 14),
				                  static_cast<float>(TerrainGen::SampleSurfaceY(
				                      static_cast<float>(x * 4 - 14), static_cast<float>(z * 4 - 14), params) + 3),
				                  static_cast<float>(z * 4 - 14)};
				light.castsShadows = true;
				worldSession.lighting.Add(light);
			}
		}
		std::fprintf(stderr, "Benchmark: 1920x1080, seed 12345, %dx%d world, %s, GPU: %s\n",
		             params.worldWidth, params.worldDepth,
		             firstTorchBenchmark ? "no initial emitters; physics paused to isolate placement" :
		             emitterBenchmark ? "8 placed emitters; physics paused to isolate placement" : "64 shadowed lights",
		             reinterpret_cast<const char*>(glGetString(GL_RENDERER)));
	}

	// main loop
	Uint64 previousCounter = SDL_GetPerformanceCounter();
	double fpsAccumulatedSeconds = 0.0;
	int fpsFrameCount = 0;
	int displayedFps = 0;
	int winWidth = 0;
	int winHeight = 0;
	constexpr int benchmarkWarmupFrames = 120;
	constexpr int benchmarkSampleFrames = 60;
	int benchmarkFrames = 0;
	std::vector<double> benchmarkTimes;
	std::vector<double> benchmarkStartupTimes;

	while(true) {
		const Uint64 benchmarkStart = renderBenchmark ? SDL_GetPerformanceCounter() : 0;
		WorldSession::FrameTimings frameTimings;
		if(emitterBenchmark && (benchmarkFrames == 120 || benchmarkFrames == 140 || benchmarkFrames == 160)) {
			const int x = (benchmarkFrames - 120) / 20;
			if(!grid.AddBlock(x, benchmarkPlacementY, 0, x < 2 ? benchmarkEmitterID : benchmarkStoneID)) {
				std::fprintf(stderr, "Could not place benchmark block.\n");
				return 1;
			}
		}
		// fps calculation
		const Uint64 counter = SDL_GetPerformanceCounter();
		const double frameSeconds = static_cast<double>(counter - previousCounter)
		                            / static_cast<double>(SDL_GetPerformanceFrequency());
		// Do not turn a rendering stall into seconds of physics and world-update catch-up.
		const double dt = std::min(frameSeconds, 0.05);
		previousCounter = counter;
		fpsAccumulatedSeconds += frameSeconds;
		++fpsFrameCount;
		if(fpsAccumulatedSeconds >= 0.25) {
			displayedFps = static_cast<int>(
				static_cast<double>(fpsFrameCount) / fpsAccumulatedSeconds + 0.5);
			fpsAccumulatedSeconds -= 0.25;
			fpsFrameCount = 0;
		}

		worldSession.mouseDeltaX = 0.0f;
		worldSession.mouseDeltaY = 0.0f;

		// events
		SDL_Event event;
		while(SDL_PollEvent(&event)) {
			debugOverlay.ProcessEvent(event);

			if(event.type == SDL_EVENT_QUIT) { goto stop_mainloop; }

			if(event.type == SDL_EVENT_KEY_DOWN) {
				const bool* const kbs = SDL_GetKeyboardState(nullptr);
				if(ChordPressed(event.key.scancode, kbs, keybinds.quit)) { goto stop_mainloop; }
			}

			if(ctx.gameState == GameState::PLAYING || ctx.gameState == GameState::PAUSE_MENU) {
				worldSession.ProcessEvent(event, ctx);
			}

			if(event.type == SDL_EVENT_WINDOW_RESIZED) {
				winWidth  = event.window.data1;
				winHeight = event.window.data2;
			}
		}

		// sync window size and viewport
		SDL_GetWindowSize(window.get(), &winWidth, &winHeight);
		glViewport(0, 0, winWidth, winHeight);

		// scale UI based on window dimensions
		if (winHeight > 0) {
			static float prevUiScale = -1.0f;
			const float uiScale = std::max(0.5f, std::min(2.0f,
			                          static_cast<float>(winHeight) / 900.0f));
			if (uiScale != prevUiScale) {
				ImGui::GetStyle() = imguiDefaultStyle;
				ImGui::GetStyle().ScaleAllSizes(uiScale);
				ImGuiStyle& s = ImGui::GetStyle();
				s.SeparatorSize          = std::max(1.0f, s.SeparatorSize);
				s.SeparatorTextBorderSize = std::max(1.0f, s.SeparatorTextBorderSize);
				s.WindowBorderSize       = std::max(1.0f, s.WindowBorderSize);
				s.PopupBorderSize        = std::max(1.0f, s.PopupBorderSize);
				ImGui::GetIO().FontGlobalScale = uiScale;
				prevUiScale = uiScale;
			}
		}

		// clear
		glClearColor(0.08f, 0.10f, 0.14f, 1.0f);
		glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

		if(ctx.gameState == GameState::PLAYING || ctx.gameState == GameState::PAUSE_MENU) {
			if(worldSession.Frame(dt, displayedFps, winWidth, winHeight, ctx,
			                      emitterBenchmark ? &frameTimings : nullptr)) {
				menuSession.worldEntries.clear();
				menuSession.selectedIdx = -1;
			}
		} else {
			if(menuSession.Frame(winWidth, winHeight, ctx, worldSession)) {
				goto stop_mainloop;
			}
			if(ctx.gameState == GameState::PLAYING) {
				// World loading occurred inside the menu frame; it is not simulation time.
				previousCounter = SDL_GetPerformanceCounter();
				fpsAccumulatedSeconds = 0.0;
				fpsFrameCount = 0;
			}
		}

		if(ctx.screenshotRequested) {
			const std::string screenshotPath = BuildScreenshotPath();
			if(SaveScreenshotPNG(window.get(), screenshotPath)) {
				std::fprintf(stderr, "Screenshot saved to: %s\n", screenshotPath.c_str());
			} else {
				std::fprintf(stderr, "Warning: screenshot capture failed (%s)\n", SDL_GetError());
			}
			ctx.screenshotRequested = false;
		}

		SDL_GL_SwapWindow(window.get());
		if(renderBenchmark) {
			glFinish();
			const double frameMs = 1000.0 * static_cast<double>(SDL_GetPerformanceCounter() - benchmarkStart) /
			                       static_cast<double>(SDL_GetPerformanceFrequency());
			if(benchmarkFrames < 5 || frameMs >= 100.0 ||
			   (emitterBenchmark && benchmarkFrames >= 120 && (benchmarkFrames - 120) % 20 < 8))
				std::fprintf(stderr, "Benchmark frame %d: %.2f ms (simulation dt %.2f ms, falling blocks %zu)\n",
					benchmarkFrames + 1, frameMs, dt * 1000.0, physics.GetFallingBlocks().size());
			if(emitterBenchmark && benchmarkFrames >= 120 && (benchmarkFrames - 120) % 20 < 8)
				std::fprintf(stderr, "Placement phases: simulation %.2f, meshes %.2f, fluids %.2f, sun %.2f, lights %.2f, sky %.2f, point shadows %.2f, draw %.2f ms\n",
					frameTimings.simulation, frameTimings.meshes, frameTimings.fluids, frameTimings.sunShadows, frameTimings.lights,
					frameTimings.skylight, frameTimings.pointShadows, frameTimings.draw);
			if(benchmarkFrames++ < benchmarkWarmupFrames) {
				benchmarkStartupTimes.push_back(frameMs);
			} else {
				benchmarkTimes.push_back(frameMs);
			}
			if(benchmarkTimes.size() == benchmarkSampleFrames) {
				if(emitterBenchmark) {
					const char* labels[] = {
						firstTorchBenchmark ? "emitter 0->1" : "emitter 8->9",
						firstTorchBenchmark ? "emitter 1->2" : "emitter 9->10", "non-emitting block"};
					for(int i = 0; i < 3; ++i) {
						const auto begin = benchmarkTimes.begin() + i * 20;
						std::fprintf(stderr, "Placement benchmark %s: first frame %.2f ms, eight-frame maximum %.2f ms\n",
							labels[i], *begin, *std::max_element(begin, begin + 8));
					}
				}
				const auto slowest = std::max_element(benchmarkStartupTimes.begin(), benchmarkStartupTimes.end());
				std::fprintf(stderr, "Benchmark startup maximum: %.2f ms at frame %zu (%d frames)\n",
					*slowest, static_cast<std::size_t>(slowest - benchmarkStartupTimes.begin()) + 1,
					benchmarkWarmupFrames);
				double totalMs = 0.0;
				for(double ms : benchmarkTimes) totalMs += ms;
				std::sort(benchmarkTimes.begin(), benchmarkTimes.end());
				std::fprintf(stderr, "Benchmark result: %.1f FPS, mean %.2f ms, p95 %.2f ms (%d frames)\n",
				             1000.0 * benchmarkSampleFrames / totalMs, totalMs / benchmarkSampleFrames,
				             benchmarkTimes[56], benchmarkSampleFrames);
				goto stop_mainloop;
			}
		}
	}

stop_mainloop:
	
	Grid::ReleaseSharedGLResources();
	return 0;
}
