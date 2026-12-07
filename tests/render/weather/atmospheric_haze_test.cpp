// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "render/weather/atmospheric_haze.h"

#include <gtest/gtest.h>

namespace vecosim::render {
namespace {

weather::WeatherParameters Haze(const float extinction_per_meter) {
    weather::WeatherParameters parameters;
    parameters.haze_enabled = true;
    parameters.extinction_per_meter = extinction_per_meter;
    parameters.haze_scale_height_meters = 250.0F;
    return parameters;
}

TEST(AtmosphericHazeTest, CarriesTheHazeOfTheWeather) {
    const glm::vec3 color {0.74F, 0.76F, 0.80F};

    const AtmosphericHaze haze = HazeOf(Haze(2e-3F), color, true);

    EXPECT_FLOAT_EQ(haze.extinction_per_meter, 2e-3F);
    EXPECT_FLOAT_EQ(haze.scale_height_meters, 250.0F);
    EXPECT_EQ(haze.display_color, color);
    EXPECT_TRUE(haze.tone_mapping);
}

TEST(AtmosphericHazeTest, IsClearAirWithoutHaze) {
    weather::WeatherParameters parameters = Haze(2e-3F);
    parameters.haze_enabled = false;

    const AtmosphericHaze haze = HazeOf(parameters, glm::vec3(1.0F), true);

    EXPECT_FLOAT_EQ(haze.extinction_per_meter, 0.0F) << "an extinction of 0 leaves the transparent colors untouched";
    EXPECT_FALSE(haze.tone_mapping);
}

TEST(AtmosphericHazeTest, RainIsVisibleOnlyWithStreaks) {
    weather::WeatherParameters parameters;
    EXPECT_FALSE(RainVisible(parameters));

    parameters.rain_enabled = true;
    EXPECT_FALSE(RainVisible(parameters));

    parameters.particle_count = 100;
    EXPECT_TRUE(RainVisible(parameters));

    parameters.rain_enabled = false;
    EXPECT_FALSE(RainVisible(parameters));
}

}  // namespace
}  // namespace vecosim::render
