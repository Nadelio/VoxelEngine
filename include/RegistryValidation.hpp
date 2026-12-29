#pragma once

#include <charconv>
#include <cstdio>
#include <string>
#include <vector>

#include "BiomeRegistry.hpp"
#include "BlockRegistry.hpp"
#include "FluidRegistry.hpp"

inline std::vector<std::string> RegistryReferenceWarnings(const BlockRegistry& blocks,
                                                          const BiomeRegistry* biomes,
                                                          const FluidRegistry* fluids) {
    std::vector<std::string> warnings;
    const auto warn = [&](const std::string& owner, const std::string& field,
                          const std::string& target) {
        warnings.push_back(owner + " " + field + " references unknown '" + target + "'");
    };
    const auto blockByReference = [&](const std::string& name) -> const BlockData* {
        uint32_t id = 0;
        const auto parsed = std::from_chars(name.data(), name.data() + name.size(), id);
        if (parsed.ec == std::errc{} && parsed.ptr == name.data() + name.size()) return blocks.Get(id);
        return blocks.GetByName(name);
    };
    const auto fluidByReference = [&](const std::string& name) -> const FluidData* {
        if (!fluids) return nullptr;
        uint32_t id = 0;
        const auto parsed = std::from_chars(name.data(), name.data() + name.size(), id);
        if (parsed.ec == std::errc{} && parsed.ptr == name.data() + name.size()) return fluids->Get(id);
        return fluids->GetByName(name);
    };
    const auto checkBiomes = [&](const std::string& owner, const std::string& field,
                                 const std::vector<std::string>& names, bool allowAll) {
        if (!biomes) return;
        for (const auto& name : names)
            if (!(allowAll && name == "all") && !biomes->GetById(name)) warn(owner, field, name);
    };
    for (const auto& [name, group] : blocks.Groups())
        checkBiomes("block group '" + name + "'", "biome", group.terrain.biomes, true);
    for (const auto& [id, block] : blocks.Blocks()) {
        (void)id;
        const std::string owner = "block '" + block.name + "'";
        for (const auto& group : block.groups)
            if (!blocks.GetGroup(group)) warn(owner, "group", group);
        checkBiomes(owner, "biome", block.terrain.biomes, true);
        checkBiomes(owner, "growth.biome", block.growth.biomes, false);
        if (!block.decay.requiredBlockName.empty() && !blocks.GetByName(block.decay.requiredBlockName))
            warn(owner, "decay.source", block.decay.requiredBlockName);
        if (!block.decay.requiredGroup.empty() && !blocks.GetGroup(block.decay.requiredGroup))
            warn(owner, "decay.group", block.decay.requiredGroup);
        if (block.decay.replacementID && !blocks.Get(*block.decay.replacementID))
            warn(owner, "decay.replacement", std::to_string(*block.decay.replacementID));
        if (!block.decay.replacementName.empty() && !blocks.GetByName(block.decay.replacementName))
            warn(owner, "decay.replacement", block.decay.replacementName);
        if (block.growth.replacementID && !blocks.Get(*block.growth.replacementID))
            warn(owner, "growth.replacement", std::to_string(*block.growth.replacementID));
        if (!block.growth.replacementName.empty() && block.growth.replacementName != "OAK_TREE" &&
            !blocks.GetByName(block.growth.replacementName))
            warn(owner, "growth.replacement", block.growth.replacementName);
        if (block.growth.replacementName == "OAK_TREE") {
            if (!blocks.GetByName("OAK_LOG")) warn(owner, "growth.OAK_TREE", "OAK_LOG");
            if (!blocks.GetByName("OAK_LEAVES")) warn(owner, "growth.OAK_TREE", "OAK_LEAVES");
        }
        if (fluids && block.temperatureTransform.enabled) {
            const auto& rule = block.temperatureTransform;
            if (!rule.replacementName.empty()) {
                if (!fluids->GetByName(rule.replacementName))
                    warn(owner, "temperature_transform.replacement", rule.replacementName);
            } else if (!fluids->Get(rule.replacementID)) {
                warn(owner, "temperature_transform.replacement", std::to_string(rule.replacementID));
            }
        }
    }
    if (!fluids) return warnings;
    for (const auto& [id, fluid] : fluids->Fluids()) {
        (void)id;
        const std::string owner = "fluid '" + fluid.name + "'";
        checkBiomes(owner, "biome", fluid.biomes, true);
        for (const auto& group : fluid.groups)
            if (!fluids->GetGroup(group)) warn(owner, "group", group);
        for (const auto& interaction : fluid.interactions) {
            using Target = FluidInteractionEntry::TargetType;
            bool exists = false;
            if (interaction.targetType == Target::Block) exists = blockByReference(interaction.targetName) != nullptr;
            else if (interaction.targetType == Target::Fluid) exists = fluidByReference(interaction.targetName) != nullptr;
            else exists = blocks.GetGroup(interaction.targetName) || fluids->GetGroup(interaction.targetName);
            if (!exists) warn(owner, "interaction target", interaction.targetName);
            if (!blockByReference(interaction.changeTo) && !fluidByReference(interaction.changeTo))
                warn(owner, "interaction change_to", interaction.changeTo);
        }
        const auto& rule = fluid.temperatureTransform;
        if (rule.enabled) {
            if (!rule.replacementName.empty()) {
                if (!blocks.GetByName(rule.replacementName))
                    warn(owner, "temperature_transform.replacement", rule.replacementName);
            } else if (!blocks.Get(rule.replacementID)) {
                warn(owner, "temperature_transform.replacement", std::to_string(rule.replacementID));
            }
            if (!rule.requireAboveName.empty() && !blocks.GetByName(rule.requireAboveName))
                warn(owner, "temperature_transform.require_above", rule.requireAboveName);
        }
    }
    return warnings;
}

inline void WarnRegistryReferences(const BlockRegistry& blocks, const BiomeRegistry* biomes,
                                   const FluidRegistry* fluids) {
    for (const auto& warning : RegistryReferenceWarnings(blocks, biomes, fluids))
        std::fprintf(stderr, "Warning: %s.\n", warning.c_str());
}
