// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

// Wet road surfaces. The wetness of the lanes comes from the OSI water film (weather/road_wetness.h) and is drawn into
// a top-down map around the camera (render/weather/road_wetness_map.h): red is the water film, green one minus the
// puddle threshold, blue the standing water. Only surfaces of items marked as road surface (the environment) that face
// up get wet, so walls, vehicles and the underside of bridges stay dry.
//
// The puddles are the same value noise as PuddleNoise() in weather/road_wetness.cpp, with the same integer hash, so a
// share of the surface lies under puddles where the noise exceeds the threshold in the map.

uniform bool road_wetness_enabled;
uniform bool road_surface;
uniform vec4 road_wetness_levels[2];  // (center x, center y, 1 / side length, 0) of the fine and the coarse level
uniform sampler2DArray road_wetness_map;

// A facet gets wet if its normal is at most 45 degrees from up.
const float kWetFacingUp = 0.7071;
// Half width of the soft edge of a puddle, in units of the noise.
const float kPuddleEdge = 0.03;
// Map texels within this distance of the edge of a level are not used: there the clamped texture would smear.
const float kLevelMargin = 0.002;

struct RoadWater {
    float film;      // coverage by a thin film of water, [0, 1]
    float puddle;    // under a puddle or standing water, [0, 1]
    float standing;  // standing water over the whole surface, [0, 1]
};

// lowbias32 (Chris Wellons), as PuddleCellHash() in weather/road_wetness.cpp.
float PuddleCellHash(ivec2 cell)
{
    uint hash = (uint(cell.x) * 0x8da6b343u) ^ (uint(cell.y) * 0xd8163841u);
    hash ^= hash >> 16u;
    hash *= 0x7feb352du;
    hash ^= hash >> 15u;
    hash *= 0x846ca68bu;
    hash ^= hash >> 16u;
    return float(hash >> 8u) * (1.0 / 16777216.0);
}

float PuddleValueNoise(vec2 position, float cell_meters, ivec2 offset)
{
    vec2 scaled = position / cell_meters;
    vec2 cell = floor(scaled);
    vec2 fraction = scaled - cell;
    vec2 fade = fraction * fraction * (3.0 - 2.0 * fraction);
    ivec2 index = ivec2(cell) + offset;
    float bottom = mix(PuddleCellHash(index), PuddleCellHash(index + ivec2(1, 0)), fade.x);
    float top = mix(PuddleCellHash(index + ivec2(0, 1)), PuddleCellHash(index + ivec2(1, 1)), fade.x);
    return mix(bottom, top, fade.y);
}

float PuddleNoise(vec2 position)
{
    return 0.65 * PuddleValueNoise(position, 2.0, ivec2(0)) + 0.35 * PuddleValueNoise(position, 0.5, ivec2(1013, 7919));
}

// The map at a ground position: the fine level near the camera, the coarse one further away, dry beyond both.
vec3 SampleRoadWetnessMap(vec2 position)
{
    for (int level = 0; level < 2; ++level) {
        vec2 uv = (position - road_wetness_levels[level].xy) * road_wetness_levels[level].z + 0.5;
        if (all(greaterThan(uv, vec2(kLevelMargin))) && all(lessThan(uv, vec2(1.0 - kLevelMargin)))) {
            return texture(road_wetness_map, vec3(uv, float(level))).rgb;
        }
    }
    return vec3(0.0);
}

// The water on a surface point with its geometric normal (world frame, z up).
RoadWater RoadWaterAt(vec3 position, vec3 geometric_normal)
{
    RoadWater water = RoadWater(0.0, 0.0, 0.0);
    if (!road_wetness_enabled || !road_surface || geometric_normal.z < kWetFacingUp) {
        return water;
    }
    vec3 map = SampleRoadWetnessMap(position.xy);
    water.film = map.r;
    water.standing = map.b;
    if (map.g > 0.0) {
        float threshold = 1.0 - map.g;
        water.puddle = smoothstep(threshold - kPuddleEdge, threshold + kPuddleEdge, PuddleNoise(position.xy));
    }
    water.puddle = max(water.puddle, water.standing);
    return water;
}
