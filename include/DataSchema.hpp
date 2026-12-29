#pragma once

#include <string>

#include "DataFormat.hpp"

namespace DataFormat {
    bool ApplySchema(const std::string& source, const std::string& expectedTag,
                     Document& document, std::string& error);
}
