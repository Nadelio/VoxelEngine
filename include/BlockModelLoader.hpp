#pragma once

#include <string>
#include <vector>

#include "BlockRegistry.hpp"

bool LoadBlockModel(const std::string& path, std::vector<BlockModelVertex>& vertices,
                    std::string& error);
