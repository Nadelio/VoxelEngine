#pragma once

#include <string>
#include <vector>

#include "BlockRegistry.hpp"

struct BlockModelNode {
    std::string name;
    glm::vec3 origin;
    int index = -1;
};

bool LoadBlockModel(const std::string& path, std::vector<BlockModelVertex>& vertices,
                    std::string& error, std::vector<BlockModelNode>* nodes = nullptr,
                    bool* hasAnimations = nullptr,
                    std::shared_ptr<const BlockAnimationModel>* animation = nullptr);
