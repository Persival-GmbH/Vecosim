// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "visualization/render_options.h"

namespace vecosim::visualization {

std::vector<int> AntiAliasingLevels(const int max_samples) {
    std::vector<int> levels {0};
    for (int samples = 2; samples <= max_samples; samples *= 2) {
        levels.push_back(samples);
    }
    return levels;
}

}  // namespace vecosim::visualization
