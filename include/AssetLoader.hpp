#pragma once

#include <algorithm>
#include <array>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <filesystem>
#include <initializer_list>
#include <limits>
#include <string>

#include "AtlasTexture.hpp"
#include "BiomeRegistry.hpp"
#include "BlockModelLoader.hpp"
#include "BlockModelConfig.hpp"
#include "BlockRegistry.hpp"
#include "DataFormat.hpp"
#include "FluidRegistry.hpp"
#include "TerrainGen.hpp"

inline bool ParseBlockDecayDirections(const DataFormat::Value& value, std::array<bool, 6>& directions) {
	if(!value.IsArray() || value.AsArray().elemType != DataFormat::TypedArray::ElemType::Tag ||
	   value.AsArray().elements.empty()) return false;
	for(const auto& elem : value.AsArray().elements) {
		if(!elem || !elem->IsTag()) return false;
		const std::string& tag = elem->AsTag().name;
		if(tag == "all") {
			directions.fill(true);
		} else if(tag == "sides") {
			directions[static_cast<size_t>(CubeFace::Front)] = true;
			directions[static_cast<size_t>(CubeFace::Back)] = true;
			directions[static_cast<size_t>(CubeFace::Left)] = true;
			directions[static_cast<size_t>(CubeFace::Right)] = true;
		} else {
			CubeFace face;
			if      (tag == "top")    face = CubeFace::Top;
			else if (tag == "bottom") face = CubeFace::Bottom;
			else if (tag == "left")   face = CubeFace::Left;
			else if (tag == "right")  face = CubeFace::Right;
			else if (tag == "front")  face = CubeFace::Front;
			else if (tag == "back")   face = CubeFace::Back;
			else return false;
			directions[static_cast<size_t>(face)] = true;
		}
	}
	return true;
}

// Parses a blocks.data file and registers all groups and block definitions
// into `registry`. Returns false on failure.
inline bool LoadBlocks(const std::string& path, const AtlasTexture* atlas, BlockRegistry& registry) {
	std::string parseError;
	const auto doc = DataFormat::ParseRegistryFile(path, "block", &parseError);
	if(!doc) {
		std::fprintf(stderr, "Failed to parse blocks from '%s': %s\n", path.c_str(), parseError.c_str());
		return false;
	}

	static constexpr std::array<const char*, 6> kFaceNames = {
		"front", "back", "left", "right", "top", "bottom"
	};

	auto parseTerrain = [](const DataFormat::Object& obj) -> TerrainInfo {
		TerrainInfo t;
		if(const auto* v = obj.Get("temp"); v && v->IsFloatRange()) {
			t.temperatureMin = static_cast<float>(v->AsFloatRange().lo);
			t.temperatureMax = static_cast<float>(v->AsFloatRange().hi);
			t.hasGenRules = true;
		}
		if(const auto* v = obj.Get("elevation"); v && v->IsIntRange()) {
			t.elevationMin = static_cast<int>(v->AsIntRange().lo);
			t.elevationMax = static_cast<int>(v->AsIntRange().hi);
			t.hasGenRules = true;
			t.hasElevationRule = true;
		}
		if(const auto* v = obj.Get("depth"); v && v->IsIntRange()) {
			t.depthMin = static_cast<int>(v->AsIntRange().lo);
			t.depthMax = static_cast<int>(v->AsIntRange().hi);
			t.hasGenRules = true;
		}
		if(const auto* v = obj.GetPresent("biome")) {
			if(v->IsArray()) {
				for(const auto& elem : v->AsArray().elements) {
					if(elem && elem->IsTag()) t.biomes.push_back(elem->AsTag().name);
				}
			}
			t.hasGenRules = true;
		} else {
			t.biomes.push_back("all");
		}
		return t;
	};

	auto parseSingleName = [](const DataFormat::Value& value, std::string& name) {
		const DataFormat::Value* v = &value;
		if(v->IsArray()) {
			const auto& arr = v->AsArray();
			if(arr.elemType != DataFormat::TypedArray::ElemType::Tag ||
			   arr.elements.size() != 1 || !arr.elements[0]) return false;
			v = arr.elements[0].get();
		}
		if(v->IsTag()) name = v->AsTag().name;
		else if(v->IsString()) name = v->AsString();
		else return false;
		return !name.empty();
	};

	for(const auto& [key, val] : doc->entries) {
		if(key != "group" || !val.IsObject()) { continue; }
		const DataFormat::Object& obj = val.AsObject();
		const DataFormat::Value* nameVal = obj.Get("name");
		if(!nameVal || !nameVal->IsString()) { continue; }
		BlockGroupData grp;
		grp.name    = nameVal->AsString();
		grp.terrain = parseTerrain(obj);
		if(const auto* v = obj.Get("gen_tag"); v && v->IsTag()) {
			const std::string& tag = v->AsTag().name;
			if      (tag == "blob") grp.genTag = GenTag::Blob;
			else if (tag == "vein") grp.genTag = GenTag::Vein;
			else                    grp.genTag = GenTag::Mix;
		}
		registry.RegisterGroup(grp);
	}

	for(const auto& [key, val] : doc->entries) {
		if(key != "block" || !val.IsObject()) { continue; }
		const DataFormat::Object& obj = val.AsObject();

		const DataFormat::Value* idVal      = obj.Get("id");
		const DataFormat::Value* nameVal    = obj.Get("name");
		const DataFormat::Value* gravityVal = obj.Get("gravity");
		if(!idVal || !nameVal || !gravityVal) { continue; }
		if(!idVal->IsInt() || !nameVal->IsString() || !gravityVal->IsBool()) { continue; }

		const uint32_t    id      = static_cast<uint32_t>(idVal->AsInt());
		const std::string name    = nameVal->AsString();
		const bool        gravity = gravityVal->AsBool();

		const DataFormat::Object* texture = &obj;
		if(const auto* v = obj.GetPresent("texture")) {
			if(!v->IsObject()) {
				std::fprintf(stderr, "Invalid texture for block %s; expected an object.\n", name.c_str());
				return false;
			}
			for(const char* face : kFaceNames) {
				if(obj.GetPresent(face)) {
					std::fprintf(stderr, "Block %s mixes nested and top-level texture faces.\n", name.c_str());
					return false;
				}
			}
			texture = &v->AsObject();
			for(const auto& [key, value] : texture->entries) {
				(void)value;
				bool known = key == "custom_texture" || key == "material";
				for(const char* face : kFaceNames) known = known || key == face;
				if(!known) {
					std::fprintf(stderr, "Invalid texture field %s for block %s.\n",
					             key.c_str(), name.c_str());
					return false;
				}
			}
		}
		FaceTileMap ftm{};
		bool valid = true;
		for(int i = 0; i < 6; ++i) {
			const DataFormat::Value* faceVal = texture->Get(kFaceNames[i]);
			if(!faceVal || !faceVal->IsArray()) { valid = false; break; }
			const DataFormat::TypedArray& arr = faceVal->AsArray();
			if(arr.elements.size() < 2 ||
			   (texture != &obj && (arr.elemType != DataFormat::TypedArray::ElemType::Int ||
			                        arr.elements.size() != 2))) { valid = false; break; }
			const DataFormat::Value& fx = *arr.elements[0];
			const DataFormat::Value& fy = *arr.elements[1];
			if(!fx.IsInt() || !fy.IsInt()) { valid = false; break; }
			ftm[i] = FaceTile{static_cast<int>(fx.AsInt()), static_cast<int>(fy.AsInt())};
		}
		if(!valid) {
			if(texture != &obj) {
				std::fprintf(stderr, "Invalid texture faces for block %s.\n", name.c_str());
				return false;
			}
			continue;
		}

		BlockData blockDef;
		blockDef.blockID           = id;
		blockDef.name              = name;
		blockDef.faceTiles         = ftm;
		blockDef.atlas             = atlas;
		blockDef.affectedByGravity = gravity;
		auto readTexturePath = [&](const DataFormat::Object& source, const char* field,
		                           std::string& destination) {
			const auto* v = source.GetPresent(field);
			if(!v) return true;
			if(!v->IsString() || v->AsString().empty()) {
				std::fprintf(stderr, "Invalid %s for block %s; expected a nonempty path.\n",
				             field, name.c_str());
				return false;
			}
			destination = v->AsString();
			return true;
		};
		const auto resolveTexturePath = [&](const std::string& value) {
			std::filesystem::path texturePath(value);
			if(texturePath.is_relative()) {
				std::filesystem::path dataDir = std::filesystem::absolute(path).parent_path();
				while(!dataDir.empty() && dataDir.filename() != "data") {
					const auto parent = dataDir.parent_path();
					if(parent == dataDir) break;
					dataDir = parent;
				}
				const auto textureRoot = dataDir.filename() == "data" &&
					dataDir.parent_path().filename() == "assets"
					? dataDir.parent_path() / "textures"
					: std::filesystem::path("assets") / "textures";
				texturePath = textureRoot / texturePath;
			}
			return texturePath.lexically_normal().string();
		};
		if(!readTexturePath(*texture, "custom_texture", blockDef.customTexturePath)) return false;
		if(!blockDef.customTexturePath.empty()) {
			blockDef.customTextureFile = resolveTexturePath(blockDef.customTexturePath);
			blockDef.customAtlas = std::make_shared<AtlasTexture>();
		}
		if(const auto* v = texture->GetPresent("material")) {
			if(!v->IsObject()) {
				std::fprintf(stderr, "Invalid material for block %s; expected an object.\n", name.c_str());
				return false;
			}
			const auto& material = v->AsObject();
			for(const auto& [key, value] : material.entries) {
				(void)value;
				if(key != "emission_texture" && key != "metallic_texture" &&
				   key != "roughness_texture") {
					std::fprintf(stderr, "Invalid material field %s for block %s.\n",
					             key.c_str(), name.c_str());
					return false;
				}
			}
			if(!readTexturePath(material, "emission_texture", blockDef.emissionTexturePath) ||
			   !readTexturePath(material, "metallic_texture", blockDef.metallicTexturePath) ||
			   !readTexturePath(material, "roughness_texture", blockDef.roughnessTexturePath)) return false;
		}
		if(!blockDef.emissionTexturePath.empty() || !blockDef.metallicTexturePath.empty() ||
		   !blockDef.roughnessTexturePath.empty()) {
			blockDef.materialTextures = std::make_shared<MaterialTextures>();
			const std::array<std::string, 3> paths = {
				blockDef.emissionTexturePath, blockDef.metallicTexturePath, blockDef.roughnessTexturePath
			};
			for(std::size_t i = 0; i < paths.size(); ++i) {
				if(paths[i].empty()) continue;
				blockDef.materialTextures->files[i] = resolveTexturePath(paths[i]);
				blockDef.materialTextures->textures[i] = std::make_shared<AtlasTexture>();
			}
		}
		if(const auto* value = obj.GetPresent("emits_light")) {
			if(!value->IsObject()) {
				std::fprintf(stderr, "Invalid emits_light for block %s; expected an object.\n", name.c_str());
				return false;
			}
			const auto& light = value->AsObject();
			for(const auto& [key, field] : light.entries) {
				(void)field;
				if(key != "position" && key != "color" && key != "intensity" &&
				   key != "range" && key != "flicker_period") {
					std::fprintf(stderr, "Invalid emits_light field %s for block %s.\n", key.c_str(), name.c_str());
					return false;
				}
			}
			const auto number = [](const DataFormat::Value& v, float& result) {
				if(!v.IsInt() && !v.IsFloat()) return false;
				const double n = v.IsInt() ? static_cast<double>(v.AsInt()) : v.AsFloat();
				if(!std::isfinite(n) || std::abs(n) > (std::numeric_limits<float>::max)()) return false;
				result = static_cast<float>(n);
				return std::isfinite(result);
			};
			const auto vector = [&](const DataFormat::Value* v, glm::vec3& result) {
				if(!v || !v->IsArray()) return false;
				const auto& a = v->AsArray();
				if(a.elements.size() != 3 ||
				   (a.elemType != DataFormat::TypedArray::ElemType::Float &&
				    a.elemType != DataFormat::TypedArray::ElemType::Int)) return false;
				return number(*a.elements[0], result.x) && number(*a.elements[1], result.y) &&
				       number(*a.elements[2], result.z);
			};
			const auto interval = [&](const DataFormat::Value* v, glm::vec2& result) {
				if(!v) return false;
				if(v->IsFloatRange()) {
					const auto& r = v->AsFloatRange();
					if(!std::isfinite(r.lo) || !std::isfinite(r.hi) ||
					   std::abs(r.lo) > (std::numeric_limits<float>::max)() ||
					   std::abs(r.hi) > (std::numeric_limits<float>::max)()) return false;
					result = {static_cast<float>(r.lo), static_cast<float>(r.hi)};
				} else if(v->IsIntRange()) {
					const auto& r = v->AsIntRange();
					result = {static_cast<float>(r.lo), static_cast<float>(r.hi)};
				} else {
					if(!number(*v, result.x)) return false;
					result.y = result.x;
				}
				return std::isfinite(result.x) && std::isfinite(result.y) && result.x <= result.y;
			};
			BlockLightEmission emission;
			if(!vector(light.Get("position"), emission.position) ||
			   !interval(light.Get("intensity"), emission.intensity) ||
			   !interval(light.Get("range"), emission.range) ||
			   emission.intensity.x < 0.0f || emission.range.x < 0.001f ||
			   (light.GetPresent("color") && (!vector(light.GetPresent("color"), emission.color) ||
			    glm::any(glm::lessThan(emission.color, glm::vec3(0.0f)))))) {
				std::fprintf(stderr, "Invalid emits_light values for block %s.\n", name.c_str());
				return false;
			}
			if(const auto* period = light.GetPresent("flicker_period")) {
				float seconds = 0.0f;
				if(!number(*period, seconds) || seconds <= 0.0f) {
					std::fprintf(stderr, "Invalid flicker_period for block %s.\n", name.c_str());
					return false;
				}
				emission.flickerPeriod = seconds;
			}
			blockDef.emitsLight = emission;
		}
		if(const auto* v = obj.Get("friction"); v) {
			if(v->IsFloat()) blockDef.friction = static_cast<float>(v->AsFloat());
			else if(v->IsInt()) blockDef.friction = static_cast<float>(v->AsInt());
		}
		if(const auto* v = obj.Get("transparent"); v && v->IsBool())
			blockDef.transparent = v->AsBool();

		if(const auto* v = obj.GetPresent("layers")) {
			if(!v->IsObject()) {
				std::fprintf(stderr, "Invalid layers for block %s; expected an object.\n", name.c_str());
				return false;
			}
			blockDef.layers.enabled = true;
			const DataFormat::Object& layers = v->AsObject();
			for(const auto& [key, value] : layers.entries) {
				(void)value;
				if(key != "min" && key != "max" && key != "default" &&
				   key != "placed" && key != "generation" &&
				   key != "layers_min" && key != "layers_max" &&
				   key != "layers_default" && key != "layers_placed" &&
				   key != "layers_generation") {
					std::fprintf(stderr, "Invalid layers field %s for block %s.\n", key.c_str(), name.c_str());
					return false;
				}
			}

			auto readLayerCount = [&](std::initializer_list<const char*> keys, uint8_t& field) {
				for(const char* key : keys) {
					if(const auto* lv = layers.GetPresent(key)) {
						if(!lv->IsInt() || lv->AsInt() < 1 || lv->AsInt() > 16) return false;
						const int64_t value = lv->AsInt();
						field = static_cast<uint8_t>(value);
						break;
					}
				}
				return true;
			};
			if(!readLayerCount({"min", "layers_min"}, blockDef.layers.minLayers) ||
			   !readLayerCount({"max", "layers_max"}, blockDef.layers.maxLayers) ||
			   !readLayerCount({"default", "layers_default"}, blockDef.layers.defaultLayers)) {
				std::fprintf(stderr, "Invalid layer count for block %s.\n", name.c_str());
				return false;
			}
			blockDef.layers.placedLayers = blockDef.layers.maxLayers;
			blockDef.layers.placedMax = blockDef.layers.maxLayers;
			blockDef.layers.generationMin = blockDef.layers.defaultLayers;
			blockDef.layers.generationMax = blockDef.layers.defaultLayers;

			const DataFormat::Value* placed = layers.GetPresent("placed");
			if(!placed) placed = layers.GetPresent("layers_placed");
			const DataFormat::Value* generation = layers.GetPresent("generation");
			if(!generation) generation = layers.GetPresent("layers_generation");
			auto readRange = [&](const DataFormat::Value* value, uint8_t& low, uint8_t& high) {
				if(!value) return true;
				int64_t lo, hi;
				if(value->IsInt()) lo = hi = value->AsInt();
				else if(value->IsIntRange()) { lo = value->AsIntRange().lo; hi = value->AsIntRange().hi; }
				else return false;
				if(lo < blockDef.layers.minLayers || hi < lo || hi > blockDef.layers.maxLayers) return false;
				low = static_cast<uint8_t>(lo);
				high = static_cast<uint8_t>(hi);
				return true;
			};
			if(blockDef.layers.minLayers > blockDef.layers.maxLayers ||
			   (blockDef.layers.maxLayers != 1 && blockDef.layers.maxLayers % 2 != 0) ||
			   blockDef.layers.defaultLayers < blockDef.layers.minLayers ||
			   blockDef.layers.defaultLayers > blockDef.layers.maxLayers ||
			   !readRange(placed, blockDef.layers.placedLayers, blockDef.layers.placedMax) ||
			   !readRange(generation, blockDef.layers.generationMin, blockDef.layers.generationMax)) {
				std::fprintf(stderr, "Invalid layer bounds for block %s.\n", name.c_str());
				return false;
			}
		}

		if(const auto* v = obj.Get("group"); v && v->IsArray()) {
			for(const auto& elem : v->AsArray().elements) {
				if(elem && elem->IsTag()) blockDef.groups.push_back(elem->AsTag().name);
			}
		}

		blockDef.terrain = parseTerrain(obj);

		const DataFormat::Value* modelValue = obj.GetPresent("model");
		const DataFormat::Value* customModelValue = obj.GetPresent("custom_model");
		const bool nestedModel = modelValue && modelValue->IsObject();
		if(nestedModel) {
			if(customModelValue) {
				std::fprintf(stderr, "Block %s has both nested and top-level custom_model.\n", name.c_str());
				return false;
			}
			const auto& modelObject = modelValue->AsObject();
			for(const auto& [key, value] : modelObject.entries) {
				(void)value;
				if(key != "type" && key != "custom_model") {
					std::fprintf(stderr, "Invalid model field %s for block %s.\n",
					             key.c_str(), name.c_str());
					return false;
				}
			}
			customModelValue = modelObject.GetPresent("custom_model");
			modelValue = modelObject.GetPresent("type");
			if(!modelValue) {
				std::fprintf(stderr, "Block %s has a model object without a type.\n", name.c_str());
				return false;
			}
		}
		if(const auto* v = modelValue) {
			if(v->IsArray() && v->AsArray().elemType != DataFormat::TypedArray::ElemType::Tag) {
				std::fprintf(stderr, "Invalid model for block %s; expected a model tag.\n", name.c_str());
				return false;
			}
			std::string model;
			if(!parseSingleName(*v, model) || (!v->IsArray() && !v->IsTag())) {
				std::fprintf(stderr, "Invalid model for block %s; expected a single model tag.\n", name.c_str());
				return false;
			}
			if(model == "x" || model == "cross" || model == "x_plane") blockDef.model = BlockModel::XPlane;
			else if(model == "hash" || model == "hash_plane" || model == "#")
				blockDef.model = BlockModel::HashPlane;
			else if(model == "billboard") blockDef.model = BlockModel::Billboard;
			else if(model == "custom" || model == "custom_3d" || model == "model")
				blockDef.model = BlockModel::Custom;
			else if(model != "cube") {
				std::fprintf(stderr, "Unknown model tag %s for block %s.\n", model.c_str(), name.c_str());
				return false;
			}
		}
		if(const auto* v = customModelValue; v) {
			if(!v->IsString() || v->AsString().empty()) {
				std::fprintf(stderr, "Invalid custom_model for block %s; expected a nonempty path.\n", name.c_str());
				return false;
			}
			blockDef.customModelPath = v->AsString();
		}
		std::vector<BlockModelNode> modelNodes;
		bool modelHasAnimations = false;
		if(blockDef.model == BlockModel::Custom) {
			if(blockDef.customModelPath.empty()) {
				std::fprintf(stderr, "Block %s uses a custom model but has no custom_model path.\n", name.c_str());
				return false;
			}
			std::filesystem::path modelPath(blockDef.customModelPath);
			if(modelPath.is_relative() && nestedModel) {
				std::filesystem::path dataDir = std::filesystem::absolute(path).parent_path();
				while(!dataDir.empty() && dataDir.filename() != "data") {
					const auto parent = dataDir.parent_path();
					if(parent == dataDir) break;
					dataDir = parent;
				}
				if(dataDir.filename() == "data" && dataDir.parent_path().filename() == "assets")
					modelPath = dataDir.parent_path() / "models" / modelPath;
				else
					modelPath = std::filesystem::path("assets") / "models" / modelPath;
			} else if(modelPath.is_relative() && !std::filesystem::exists(modelPath)) {
				modelPath = std::filesystem::path(path).parent_path() / modelPath;
			}
			std::string modelError;
			if(!LoadBlockModel(modelPath.lexically_normal().string(),
			                   blockDef.customModelVertices, modelError, &modelNodes, &modelHasAnimations,
			                   &blockDef.animatedModel)) {
				std::fprintf(stderr, "Failed to load custom model for block %s from '%s': %s\n",
				             name.c_str(), modelPath.string().c_str(), modelError.c_str());
				return false;
			}
		} else if(!blockDef.customModelPath.empty()) {
			std::fprintf(stderr, "Block %s has custom_model but does not use a custom model tag.\n", name.c_str());
			return false;
		}
		std::filesystem::path dataDir = std::filesystem::absolute(path).parent_path();
		while(!dataDir.empty() && dataDir.filename() != "data") {
			const auto parent = dataDir.parent_path();
			if(parent == dataDir) break;
			dataDir = parent;
		}
		if(dataDir.filename() == "data") {
			std::string modelName = name;
			std::transform(modelName.begin(), modelName.end(), modelName.begin(),
				[](unsigned char c) { return static_cast<char>(std::tolower(c)); });
			const std::filesystem::path modelComponent(modelName);
			if(modelComponent.filename() != modelComponent || modelName == "." || modelName == "..") {
				std::fprintf(stderr, "Invalid block name for model configuration: %s.\n", name.c_str());
				return false;
			}
			const auto configPath = dataDir / "models" / "blocks" / modelName / (modelName + ".data");
			std::error_code ec;
			const bool exists = std::filesystem::exists(configPath, ec);
			if(ec) {
				std::fprintf(stderr, "Cannot inspect block model configuration '%s': %s\n",
				             configPath.string().c_str(), ec.message().c_str());
				return false;
			}
			if(exists) {
				std::string configError;
				const auto configDoc = DataFormat::ParseFile(configPath.string(), &configError);
				if(!configDoc || !ParseBlockModelConfig(*configDoc, modelNodes, blockDef.modelConfig, configError)) {
					std::fprintf(stderr, "Invalid block model configuration '%s': %s\n",
					             configPath.string().c_str(), configError.c_str());
					return false;
				}
			}
		}
		if(modelHasAnimations) {
			if(blockDef.modelConfig.rootBone.empty()) {
				std::fprintf(stderr, "Animated block model %s requires a root_bone.\n", name.c_str());
				return false;
			}
			for(const auto& [state, setting] : blockDef.modelConfig.animation.states) {
				if(!blockDef.animatedModel->clips.count(setting.clip)) {
					std::fprintf(stderr, "Block %s state %s references missing clip %s.\n",
					             name.c_str(), state.c_str(), setting.clip.c_str());
					return false;
				}
			}
			for(const auto& [from, destinations] : blockDef.modelConfig.animation.transitions) {
				if(!blockDef.modelConfig.animation.states.count(from)) {
					std::fprintf(stderr, "Block %s has an unknown transition source %s.\n",
					             name.c_str(), from.c_str());
					return false;
				}
				for(const auto& [to, clip] : destinations) {
					if(!blockDef.modelConfig.animation.states.count(to) ||
					   !blockDef.animatedModel->clips.count(clip)) {
						std::fprintf(stderr, "Block %s has an invalid animation transition %s to %s.\n",
						             name.c_str(), from.c_str(), to.c_str());
						return false;
					}
				}
				BlockAnimationPlayer restPose;
				restPose.Reset(blockDef.animatedModel, blockDef.modelConfig.animation, false);
				blockDef.customModelVertices = restPose.Vertices();
				if(blockDef.emitsLight) {
					try {
						(void)restPose.NodeDelta(blockDef.modelConfig.rootNode);
					} catch(const std::runtime_error& e) {
						std::fprintf(stderr, "Animated emitter %s has an invalid root: %s\n", name.c_str(), e.what());
						return false;
					}
				}
			}
		} else if(!blockDef.modelConfig.animation.states.empty() ||
		          !blockDef.modelConfig.animation.transitions.empty()) {
			std::fprintf(stderr, "Block %s configures animations but has no animated model.\n", name.c_str());
			return false;
		}

		for(const char* field : {"decay_distance", "decay_delay", "decay_source", "decay_group",
		                         "decay_replacement", "decay_if_direction", "decay_if_clear",
		                         "decay_if_block_above"}) {
			if(obj.Get(field)) {
				std::fprintf(stderr, "Block %s has obsolete top-level %s; use a decay object.\n",
				             name.c_str(), field);
				return false;
			}
		}
		if(const auto* decayVal = obj.GetPresent("decay")) {
			if(!decayVal->IsObject()) {
				std::fprintf(stderr, "Invalid decay for block %s; expected an object.\n", name.c_str());
				return false;
			}
			const DataFormat::Object& decay = decayVal->AsObject();
			blockDef.decay.enabled = true;
			for(const auto& [key, value] : decay.entries) {
				(void)value;
				if(key != "decay_distance" && key != "decay_delay" && key != "decay_source" &&
				   key != "decay_group" && key != "decay_replacement" && key != "decay_if_direction" &&
				   key != "decay_if_clear") {
					std::fprintf(stderr, "Invalid decay field %s for block %s.\n", key.c_str(), name.c_str());
					return false;
				}
			}
			if(const auto* v = decay.GetPresent("decay_distance")) {
				if(!v->IsIntRange() || v->AsIntRange().lo < 0 ||
				   v->AsIntRange().hi < v->AsIntRange().lo ||
				   v->AsIntRange().hi > (std::numeric_limits<int>::max)()) {
					std::fprintf(stderr, "Invalid decay_distance for block %s.\n", name.c_str());
					return false;
				}
				blockDef.decay.distance = BlockDecayRule::DistanceRange{
					static_cast<int>(v->AsIntRange().lo), static_cast<int>(v->AsIntRange().hi)};
			}
			if(const auto* v = decay.GetPresent("decay_delay")) {
				if(!v->IsInt() || v->AsInt() < 0 || static_cast<uint64_t>(v->AsInt()) > UINT32_MAX) {
					std::fprintf(stderr, "Invalid decay_delay for block %s.\n", name.c_str());
					return false;
				}
				blockDef.decay.delay = static_cast<uint32_t>(v->AsInt());
			}
			for(const auto& field : {std::pair<const char*, std::string*>("decay_source", &blockDef.decay.requiredBlockName),
			                         {"decay_group", &blockDef.decay.requiredGroup}}) {
				if(const auto* v = decay.GetPresent(field.first); v && !parseSingleName(*v, *field.second)) {
					std::fprintf(stderr, "Invalid %s for block %s.\n", field.first, name.c_str());
					return false;
				}
			}
			if(const auto* v = decay.GetPresent("decay_replacement")) {
				if(v->IsInt() && v->AsInt() >= 0 && static_cast<uint64_t>(v->AsInt()) <= UINT32_MAX)
					blockDef.decay.replacementID = static_cast<uint32_t>(v->AsInt());
				else if(!parseSingleName(*v, blockDef.decay.replacementName)) {
					std::fprintf(stderr, "Invalid decay_replacement for block %s.\n", name.c_str());
					return false;
				}
			}
			if(const auto* v = decay.GetPresent("decay_if_direction");
			   v && !ParseBlockDecayDirections(*v, blockDef.decay.directions)) {
				std::fprintf(stderr, "Invalid decay_if_direction for block %s.\n", name.c_str());
				return false;
			}
			if(const auto* v = decay.GetPresent("decay_if_clear");
			   v && !ParseBlockDecayDirections(*v, blockDef.decay.clearDirections)) {
				std::fprintf(stderr, "Invalid decay_if_clear for block %s.\n", name.c_str());
				return false;
			}
		}
		if(obj.Get("growth_interval") || obj.Get("growth_replacement")) {
			std::fprintf(stderr, "Block %s has obsolete top-level growth settings; use a growth object.\n",
			             name.c_str());
			return false;
		}
		if(const auto* v = obj.GetPresent("growth"); v) {
			if(!v->IsObject()) {
				std::fprintf(stderr, "Invalid growth for block %s; expected an object.\n", name.c_str());
				return false;
			}
			blockDef.growth.enabled = true;
			const DataFormat::Object& growth = v->AsObject();
			for(const auto& [key, value] : growth.entries) {
				(void)value;
				if(key != "interval" && key != "replacement" && key != "biome") {
					std::fprintf(stderr, "Invalid growth field %s for block %s.\n", key.c_str(), name.c_str());
					return false;
				}
			}
			if(const auto* biome = growth.GetPresent("biome")) {
				if(!biome->IsArray() || biome->AsArray().elemType != DataFormat::TypedArray::ElemType::Tag ||
				   biome->AsArray().elements.empty()) {
					std::fprintf(stderr, "Invalid growth biome for block %s.\n", name.c_str());
					return false;
				}
				for(const auto& entry : biome->AsArray().elements) {
					if(!entry || !entry->IsTag()) {
						std::fprintf(stderr, "Invalid growth biome for block %s.\n", name.c_str());
						return false;
					}
					blockDef.growth.biomes.push_back(entry->AsTag().name);
				}
			}
			if(const auto* intervalValue = growth.GetPresent("interval")) {
				double minInterval = 0.0, maxInterval = 0.0;
				if(intervalValue->IsFloat()) minInterval = maxInterval = intervalValue->AsFloat();
				else if(intervalValue->IsInt()) minInterval = maxInterval = static_cast<double>(intervalValue->AsInt());
				else if(intervalValue->IsFloatRange()) {
					minInterval = intervalValue->AsFloatRange().lo;
					maxInterval = intervalValue->AsFloatRange().hi;
				} else if(intervalValue->IsIntRange()) {
					minInterval = static_cast<double>(intervalValue->AsIntRange().lo);
					maxInterval = static_cast<double>(intervalValue->AsIntRange().hi);
				}
				else {
					std::fprintf(stderr, "Invalid growth interval for block %s.\n", name.c_str());
					return false;
				}
				if(!std::isfinite(minInterval) || !std::isfinite(maxInterval) ||
				   minInterval <= 0.0 || maxInterval < minInterval ||
				   maxInterval > static_cast<double>((std::numeric_limits<float>::max)()) ||
				   static_cast<float>(minInterval) <= 0.0f) {
					std::fprintf(stderr, "Growth interval for block %s must have positive, finite, ordered bounds.\n",
					             name.c_str());
					return false;
				}
				blockDef.growth.intervalSeconds = static_cast<float>(minInterval);
				if(intervalValue->IsFloatRange() || intervalValue->IsIntRange())
					blockDef.growth.intervalMaxSeconds = static_cast<float>(maxInterval);
			}
			if(const auto* replacement = growth.GetPresent("replacement")) {
				if(replacement->IsInt() && replacement->AsInt() >= 0 &&
				   static_cast<uint64_t>(replacement->AsInt()) <= UINT32_MAX) {
					blockDef.growth.replacementID = static_cast<uint32_t>(replacement->AsInt());
				} else if(replacement->IsString() && !replacement->AsString().empty()) {
					blockDef.growth.structureName = replacement->AsString();
				} else if(!parseSingleName(*replacement, blockDef.growth.replacementName)) {
					std::fprintf(stderr, "Invalid growth replacement for block %s.\n", name.c_str());
					return false;
				}
			}
		}
		if(blockDef.growth.enabled && blockDef.growth.replacementName.empty() &&
		   blockDef.growth.structureName.empty() &&
		   !blockDef.growth.replacementID && !blockDef.layers.enabled) {
			std::fprintf(stderr, "Block %s enables growth without a replacement or layers rule.\n", name.c_str());
			return false;
		}

		if(const auto* v = obj.GetPresent("temperature_transform")) {
			if(!v->IsObject()) {
				std::fprintf(stderr, "Invalid temperature_transform for block %s; expected an object.\n", name.c_str());
				return false;
			}
			const DataFormat::Object& transform = v->AsObject();
			blockDef.temperatureTransform.enabled = true;
			if(const auto* temp = transform.Get("temp"); temp && temp->IsFloatRange()) {
				blockDef.temperatureTransform.temperatureMin = static_cast<float>(temp->AsFloatRange().lo);
				blockDef.temperatureTransform.temperatureMax = static_cast<float>(temp->AsFloatRange().hi);
			}
			if(const auto* delay = transform.Get("delay"); delay) {
				if(delay->IsFloat()) blockDef.temperatureTransform.delaySeconds = static_cast<float>(delay->AsFloat());
				else if(delay->IsInt()) blockDef.temperatureTransform.delaySeconds = static_cast<float>(delay->AsInt());
			}
			if(const auto* replacement = transform.GetPresent("replacement")) {
				if(replacement->IsTag()) blockDef.temperatureTransform.replacementName = replacement->AsTag().name;
				else if(replacement->IsString()) blockDef.temperatureTransform.replacementName = replacement->AsString();
				else if(replacement->IsInt()) blockDef.temperatureTransform.replacementID = static_cast<uint32_t>(replacement->AsInt());
				else {
					std::fprintf(stderr, "Invalid temperature_transform replacement for block %s.\n", name.c_str());
					return false;
				}
			}
		}

		if(const auto* v = obj.Get("gen_tag"); v && v->IsTag()) {
			const std::string& tag = v->AsTag().name;
			if      (tag == "blob") blockDef.genTag = GenTag::Blob;
			else if (tag == "vein") blockDef.genTag = GenTag::Vein;
			else                    blockDef.genTag = GenTag::Mix;
			blockDef.hasCustomGenTag = true;
		}

		if(const auto* v = obj.Get("can_rotate"); v && v->IsArray()) {
			for(const auto& elem : v->AsArray().elements) {
				if(!elem) continue;
				std::string tag;
				if(elem->IsTag()) tag = elem->AsTag().name;
				if(tag == "all")                      { blockDef.canRotate.x = blockDef.canRotate.y = blockDef.canRotate.z = true; break; }
				else if(tag == "none")                { break; }
				else if(tag == "X" || tag == "x")     blockDef.canRotate.x = true;
				else if(tag == "Y" || tag == "y")     blockDef.canRotate.y = true;
				else if(tag == "Z" || tag == "z")     blockDef.canRotate.z = true;
			}
		}

		if(!registry.Register(blockDef)) {
			std::fprintf(stderr, "Block registration failed for ID %u (%s).\n", id, name.c_str());
			return false;
		}
	}
	if(!registry.ResolveReferences()) {
		std::fprintf(stderr, "Invalid decay or growth block or group reference in '%s'.\n", path.c_str());
		return false;
	}
	return true;
}

// Parses a biomes.data file and populates `registry`. Returns false on failure or empty result.
inline bool LoadBiomes(const std::string& path, BiomeRegistry& registry) {
	std::string error;
	const auto doc = DataFormat::ParseRegistryFile(path, "biome", &error);
	if (!doc) {
		std::fprintf(stderr, "Failed to parse biomes from '%s': %s\n", path.c_str(), error.c_str());
		return false;
	}
	registry.Clear();
	for (const auto& [key, val] : doc->entries) {
		if (key != "biome" || !val.IsObject()) continue;
		const DataFormat::Object& obj = val.AsObject();
		BiomeData b;
		if (const auto* v = obj.Get("id");        v && v->IsString())      b.id            = v->AsString();
		if (const auto* v = obj.Get("name");      v && v->IsString())      b.displayName   = v->AsString();
		if (const auto* v = obj.Get("temp");      v && v->IsFloatRange()) {
			b.temperatureMin = static_cast<float>(v->AsFloatRange().lo);
			b.temperatureMax = static_cast<float>(v->AsFloatRange().hi);
		}
		if (const auto* v = obj.Get("elevation"); v && v->IsIntRange()) {
			b.elevationMin = static_cast<int>(v->AsIntRange().lo);
			b.elevationMax = static_cast<int>(v->AsIntRange().hi);
		}
		if (!b.id.empty()) registry.Register(b);
	}
	return !registry.Biomes().empty();
}

// Parses a fluids.data file and registers all groups and fluid definitions
// into `registry`. Returns false on failure.
inline bool LoadFluids(const std::string& path, const AtlasTexture* atlas,
					   FluidRegistry& registry, uint32_t blockIDOffset = 0) {
	std::string error;
	const auto doc = DataFormat::ParseRegistryFile(path, "fluid", &error);
	if (!doc) {
		std::fprintf(stderr, "Failed to parse fluids from '%s': %s\n", path.c_str(), error.c_str());
		return false;
	}
	if (!registry.Fluids().empty() && registry.IDOffset() != blockIDOffset) {
		std::fprintf(stderr, "Cannot load fluids with a different ID offset into an existing registry.\n");
		return false;
	}
	registry.SetIDOffset(blockIDOffset);

	static constexpr std::array<const char*, 6> kFaceNames = {
		"front", "back", "left", "right", "top", "bottom"
	};

	// Parse direction tag helper
	auto parseDirection = [](const std::string& tag) -> FluidInteractionDirection {
		if (tag == "bottom") return FluidInteractionDirection::Bottom;
		if (tag == "top")    return FluidInteractionDirection::Top;
		if (tag == "sides")  return FluidInteractionDirection::Sides;
		if (tag == "none")   return FluidInteractionDirection::None;
		return FluidInteractionDirection::Any; // "any" or unrecognised
	};

	// Register fluid groups first
	for (const auto& [key, val] : doc->entries) {
		if (key != "group" || !val.IsObject()) continue;
		const DataFormat::Object& obj = val.AsObject();
		const DataFormat::Value* nameVal = obj.Get("name");
		if (!nameVal || !nameVal->IsString()) continue;
		FluidGroupData grp;
		grp.name = nameVal->AsString();
		registry.RegisterGroup(grp);
	}

	// Register fluid definitions
	for (const auto& [key, val] : doc->entries) {
		if (key != "fluid" || !val.IsObject()) continue;
		const DataFormat::Object& obj = val.AsObject();

		const DataFormat::Value* idVal   = obj.Get("id");
		const DataFormat::Value* nameVal = obj.Get("name");
		if (!idVal || !nameVal || !idVal->IsInt() || !nameVal->IsString()) continue;

		FluidData fd;
		const int64_t localFluidID = idVal->AsInt();
		if(localFluidID < 0 || static_cast<uint64_t>(localFluidID) > UINT32_MAX ||
		   static_cast<uint64_t>(blockIDOffset) + static_cast<uint64_t>(localFluidID) > UINT32_MAX) {
			std::fprintf(stderr, "Fluid ID out of range for block offset %u.\n", blockIDOffset);
			return false;
		}
		fd.fluidID = blockIDOffset + static_cast<uint32_t>(localFluidID);
		fd.name    = nameVal->AsString();
		fd.atlas   = atlas;

		if (const auto* v = obj.Get("source_level"); v && v->IsInt())
			fd.sourceLevel = static_cast<int>(v->AsInt());
		if (const auto* v = obj.Get("creates_sources"); v && v->IsBool())
			fd.createsSources = v->AsBool();

		// Texture map (face tiles)
		bool tilesValid = true;
		for (int i = 0; i < 6; ++i) {
			const DataFormat::Value* fv = obj.Get(kFaceNames[i]);
			// fluids.data stores face tiles inside texture_map sub-object
			// fall back to top-level if not present
			if (!fv) {
				const DataFormat::Value* tmVal = obj.Get("texture_map");
				if (tmVal && tmVal->IsObject()) fv = tmVal->AsObject().Get(kFaceNames[i]);
			}
			if (!fv || !fv->IsArray()) { tilesValid = false; break; }
			const DataFormat::TypedArray& arr = fv->AsArray();
			if (arr.elements.size() < 2) { tilesValid = false; break; }
			const DataFormat::Value& fx = *arr.elements[0];
			const DataFormat::Value& fy = *arr.elements[1];
			if (!fx.IsInt() || !fy.IsInt()) { tilesValid = false; break; }
			fd.faceTiles[i] = FaceTile{ static_cast<int>(fx.AsInt()), static_cast<int>(fy.AsInt()) };
		}
		if (!tilesValid) {
			std::fprintf(stderr, "Fluid '%s' has invalid texture_map.\n", fd.name.c_str());
			return false;
		}

		// Interaction entries
		for (const auto& [eKey, eValPtr] : obj.entries) {
			if (eKey != "entry" || !eValPtr || !eValPtr->IsObject()) continue;
			const DataFormat::Object& eo = eValPtr->AsObject();

			FluidInteractionEntry entry;
			if (const auto* v = eo.Get("direction")) {
				if (v->IsNull()) entry.direction = FluidInteractionDirection::None;
				else if (v->IsTag()) entry.direction = parseDirection(v->AsTag().name);
			}
			if (const auto* v = eo.Get("change_to"); v && v->IsString())
				entry.changeTo = v->AsString();

			auto readTarget = [](const DataFormat::Value* v, std::string& target) {
				if (!v) return false;
				if (v->IsString()) target = v->AsString();
				else if (v->IsInt() && v->AsInt() >= 0 &&
				         static_cast<uint64_t>(v->AsInt()) <= UINT32_MAX)
					target = std::to_string(v->AsInt());
				else return false;
				return true;
			};
			if (readTarget(eo.Get("fluid"), entry.targetName)) {
				entry.targetType = FluidInteractionEntry::TargetType::Fluid;
				fd.interactions.push_back(entry);
			} else if (readTarget(eo.Get("block"), entry.targetName)) {
				entry.targetType = FluidInteractionEntry::TargetType::Block;
				fd.interactions.push_back(entry);
			} else if (const auto* v = eo.Get("group"); v && v->IsTag()) {
				entry.targetType = FluidInteractionEntry::TargetType::Group;
				entry.targetName = v->AsTag().name;
				fd.interactions.push_back(entry);
			}
		}

		// Generation rules (inside generation_rules sub-object)
		if (const auto* grVal = obj.Get("generation_rules"); grVal && grVal->IsObject()) {
			const DataFormat::Object& gr = grVal->AsObject();
			if (const auto* v = gr.Get("temp"); v && v->IsFloatRange()) {
				fd.tempMin = static_cast<float>(v->AsFloatRange().lo);
				fd.tempMax = static_cast<float>(v->AsFloatRange().hi);
				fd.hasTempRule = true;
				fd.hasGenRules = true;
			}
			if (const auto* v = gr.Get("elevation"); v && v->IsIntRange()) {
				fd.elevMin = static_cast<int>(v->AsIntRange().lo);
				fd.elevMax = static_cast<int>(v->AsIntRange().hi);
				fd.hasElevRule = true;
				fd.hasGenRules = true;
			}
			if (const auto* v = gr.Get("depth"); v && v->IsIntRange()) {
				fd.depthMin = static_cast<int>(v->AsIntRange().lo);
				fd.depthMax = static_cast<int>(v->AsIntRange().hi);
				fd.hasDepthRule = true;
				fd.hasGenRules = true;
			}
			if (const auto* v = gr.Get("biome"); v && v->IsArray()) {
				for (const auto& elem : v->AsArray().elements) {
					if (elem && elem->IsTag()) fd.biomes.push_back(elem->AsTag().name);
				}
				fd.hasGenRules = true;
			}
		}

		// Group membership
		if (const auto* v = obj.Get("group"); v && v->IsTag())
			fd.groups.push_back(v->AsTag().name);

		if (const auto* v = obj.GetPresent("temperature_transform")) {
			if (!v->IsObject()) {
				std::fprintf(stderr, "Invalid temperature_transform for fluid %s; expected an object.\n", fd.name.c_str());
				continue;
			}
			const DataFormat::Object& transform = v->AsObject();
			fd.temperatureTransform.enabled = true;
			if (const auto* temp = transform.Get("temp"); temp && temp->IsFloatRange()) {
				fd.temperatureTransform.temperatureMin = static_cast<float>(temp->AsFloatRange().lo);
				fd.temperatureTransform.temperatureMax = static_cast<float>(temp->AsFloatRange().hi);
			}
			if (const auto* delay = transform.Get("delay"); delay) {
				if (delay->IsFloat()) fd.temperatureTransform.delaySeconds = static_cast<float>(delay->AsFloat());
				else if (delay->IsInt()) fd.temperatureTransform.delaySeconds = static_cast<float>(delay->AsInt());
			}
			if (const auto* replacement = transform.GetPresent("replacement")) {
				if (replacement->IsTag()) fd.temperatureTransform.replacementName = replacement->AsTag().name;
				else if (replacement->IsString()) fd.temperatureTransform.replacementName = replacement->AsString();
				else if (replacement->IsInt()) fd.temperatureTransform.replacementID = static_cast<uint32_t>(replacement->AsInt());
				else {
					std::fprintf(stderr, "Invalid temperature_transform replacement for fluid %s.\n", fd.name.c_str());
					continue;
				}
			}
			if (const auto* above = transform.Get("require_above")) {
				if (above->IsTag()) fd.temperatureTransform.requireAboveName = above->AsTag().name;
				else if (above->IsString()) fd.temperatureTransform.requireAboveName = above->AsString();
			}
			if (const auto* surface = transform.Get("surface"); surface && surface->IsBool())
				fd.temperatureTransform.requireSurface = surface->AsBool();
		}

		if (!registry.Register(fd)) {
			std::fprintf(stderr, "Fluid registration failed for ID %u (%s).\n", fd.fluidID, fd.name.c_str());
			return false;
		}
	}
	return !registry.Fluids().empty();
}
