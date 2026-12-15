#pragma once

#include <string>

#include "ModelLibrary.h"

class GltfModelImporter {
public:
    // Initial importer scope: glTF 2.0 JSON with external binary buffers and
    // external image URIs; triangle primitives, one four-weight skin set,
    // and LINEAR/STEP animation samplers.
    static ModelCpuData load(const std::string& path);
};
