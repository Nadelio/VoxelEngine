#pragma once

#include <cmath>
#include <limits>
#include <string>
#include <vector>

#include "BlockModelLoader.hpp"
#include "DataFormat.hpp"

inline bool ParseBlockModelConfig(const DataFormat::Document& doc,
                                  const std::vector<BlockModelNode>& nodes,
                                  BlockModelConfig& config, std::string& error) {
    BlockModelConfig parsed;
    const auto readVector = [](const DataFormat::Value& value, glm::vec3& result) {
        if (!value.IsArray()) return false;
        const auto& array = value.AsArray();
        if (array.elements.size() != 3 ||
            (array.elemType != DataFormat::TypedArray::ElemType::Float &&
             array.elemType != DataFormat::TypedArray::ElemType::Int)) return false;
        for (std::size_t i = 0; i < 3; ++i) {
            if (!array.elements[i]) return false;
            const auto& component = *array.elements[i];
            if (!component.IsFloat() && !component.IsInt()) return false;
            const double n = component.IsFloat() ? component.AsFloat() : static_cast<double>(component.AsInt());
            if (!std::isfinite(n) || std::abs(n) > (std::numeric_limits<float>::max)()) return false;
            result[static_cast<int>(i)] = static_cast<float>(n);
        }
        return true;
    };
    for (const auto& entry : doc.entries) {
        if (entry.first == "root_bone") {
            if (!entry.second.IsString() || entry.second.AsString().empty()) {
                error = "root_bone must be a nonempty string.";
                return false;
            }
            parsed.rootBone = entry.second.AsString();
        } else if (entry.first == "hand_offset") {
            if (!entry.second.IsObject()) {
                error = "hand_offset must be an object.";
                return false;
            }
            for (const auto& [key, value] : entry.second.AsObject().entries) {
                glm::vec3* target = key == "position" ? &parsed.handPosition :
                    key == "rotation" ? &parsed.handRotation : key == "scale" ? &parsed.handScale : nullptr;
                if (!target || !value || !readVector(*value, *target)) {
                    error = "hand_offset fields must be position, rotation, or scale three-component numeric arrays.";
                    return false;
                }
            }
        } else if (entry.first == "animations") {
            if (!entry.second.IsObject()) {
                error = "animations must be an object of named states.";
                return false;
            }
            for (const auto& [name, value] : entry.second.AsObject().entries) {
                if (name.empty() || !value || !value->IsObject() || parsed.animation.states.count(name)) {
                    error = "Animation states must have unique names and object values.";
                    return false;
                }
                BlockAnimationSettings::State state;
                state.loop = name == "idle" || name == "left_hold" || name == "right_hold";
                for (const auto& [key, field] : value->AsObject().entries) {
                    if (key == "clip" && field && field->IsString() && !field->AsString().empty())
                        state.clip = field->AsString();
                    else if (key == "loop" && field && field->IsBool())
                        state.loop = field->AsBool();
                    else {
                        error = "Animation state fields must be clip (string) or loop (boolean).";
                        return false;
                    }
                }
                if (state.clip.empty()) {
                    error = "Animation states require a clip.";
                    return false;
                }
                parsed.animation.states.emplace(name, std::move(state));
            }
        } else if (entry.first == "transitions") {
            if (!entry.second.IsObject()) {
                error = "transitions must map source states to destination objects.";
                return false;
            }
            for (const auto& [from, destinations] : entry.second.AsObject().entries) {
                if (from.empty() || !destinations || !destinations->IsObject() ||
                    parsed.animation.transitions.count(from)) {
                    error = "Transition sources must be unique state names.";
                    return false;
                }
                auto& target = parsed.animation.transitions[from];
                for (const auto& [to, clip] : destinations->AsObject().entries) {
                    if (to.empty() || !clip || !clip->IsString() || clip->AsString().empty() ||
                        !target.emplace(to, clip->AsString()).second) {
                        error = "Transitions must map unique destination states to clip names.";
                        return false;
                    }
                }
            }
        } else {
            error = "Unsupported block model configuration field: " + entry.first;
            return false;
        }
    }
    if (glm::any(glm::equal(parsed.handScale, glm::vec3(0.0f)))) {
        error = "hand_offset scale components must be nonzero.";
        return false;
    }
    if (!parsed.rootBone.empty()) {
        std::size_t matches = 0;
        for (const auto& node : nodes)
            if (node.name == parsed.rootBone) {
                parsed.pivot = node.origin;
                parsed.rootNode = node.index;
                ++matches;
            }
        if (matches != 1) {
            error = "root_bone must match exactly one node in the model.";
            return false;
        }
    }
    config = parsed;
    return true;
}
