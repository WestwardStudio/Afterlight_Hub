// Copyright (c) 2026 Westward Studio. All Rights Reserved.

#include "engine_version.h"

namespace AE::Core {

std::string Version::ToString() const {
    return std::to_string(major) + '.' + std::to_string(minor) + '.' + std::to_string(patch) +
           "+build." + std::to_string(build);
}

} // namespace AE::Core
