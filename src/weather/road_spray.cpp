// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#include "weather/road_spray.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <utility>

namespace vecosim::weather {

namespace {

constexpr float kKmPerHourPerMeterPerSecond = 3.6F;
/// How the opacity falls over the life of a particle: (1 - age / lifetime) to this power.
constexpr float kFadeExponent = 1.5F;
/// Time a fresh particle takes to become fully opaque, so that it does not pop up at the wheel.
constexpr float kFadeInSeconds = 0.08F;
/// Random jitter of the emission point around the wheel contact, along and across the vehicle, in meters.
constexpr float kAlongJitterMeters = 0.2F;
constexpr float kAcrossJitterMeters = 0.15F;
/// Least share of the sideways speed and of the lift a particle gets.
constexpr float kMinLiftShare = 0.35F;
/// Share of the sideways speed that spreads the spray outwards from the wheel on average; the rest spreads it both ways.
constexpr float kOutwardShare = 0.4F;
/// The center of a particle stays at least this share of its radius above the road.
constexpr float kGroundClearanceShare = 0.3F;
/// A particle's size and opacity vary by these factors around their means, so the spray looks clumpy, not smooth.
constexpr float kMinSizeFactor = 0.6F;
constexpr float kSizeFactorRange = 0.8F;
constexpr float kMinOpacityFactor = 0.5F;
/// The swirl of a particle: its three frequencies vary by this factor around the mean frequency, and the vertical swirl
/// is weaker than the horizontal one.
constexpr float kMinFrequencyFactor = 0.6F;
constexpr float kFrequencyFactorRange = 0.8F;
constexpr float kVerticalSwirlShare = 0.6F;
constexpr float kTwoPi = 6.2831853F;
/// Speed below which a vehicle has no direction of travel.
constexpr float kMinDirectionSpeed = 0.1F;
constexpr double kSameTimeSeconds = 1e-9;

/// The random values one particle needs.
constexpr std::size_t kRandomValues = 13;

/// splitmix64 (Sebastiano Vigna): a fast, well distributed 64-bit hash.
std::uint64_t SplitMix64(std::uint64_t value) {
    value += 0x9e3779b97f4a7c15ULL;
    value = (value ^ (value >> 30U)) * 0xbf58476d1ce4e5b9ULL;
    value = (value ^ (value >> 27U)) * 0x94d049bb133111ebULL;
    return value ^ (value >> 31U);
}

/// Uniform random values in [0, 1) of one particle, from the vehicle, the wheel and the index of its emission time.
std::array<float, kRandomValues> ParticleRandoms(const std::uint64_t vehicle_id, const std::size_t wheel, const std::int64_t emission_index) {
    constexpr std::uint64_t kWheelPrime = 0x100000001b3ULL;
    constexpr std::uint64_t kIndexPrime = 0xc2b2ae3d27d4eb4fULL;
    constexpr int kMantissaBits = 24;
    constexpr float kInverse24Bit = 1.0F / 16777216.0F;
    std::uint64_t state = SplitMix64(vehicle_id ^ (static_cast<std::uint64_t>(wheel) * kWheelPrime) ^ (static_cast<std::uint64_t>(emission_index) * kIndexPrime));
    std::array<float, kRandomValues> randoms {};
    for (float& random : randoms) {
        state = SplitMix64(state);
        random = static_cast<float>(state >> (64U - kMantissaBits)) * kInverse24Bit;
    }
    return randoms;
}

float Clamp01(const float value) { return std::min(1.0F, std::max(0.0F, value)); }

}  // namespace

float SprayIntensity(const double water_film_mm, const float speed_m_per_s, const RoadSpraySettings& settings) {
    if (!std::isfinite(water_film_mm) || water_film_mm <= 0.0 || !std::isfinite(speed_m_per_s)) {
        return 0.0F;
    }
    const float water = 1.0F - static_cast<float>(std::exp(-water_film_mm / settings.water_film_scale_mm));
    const float speed_km_per_h = speed_m_per_s * kKmPerHourPerMeterPerSecond;
    const float speed = Clamp01((speed_km_per_h - settings.min_speed_km_per_h) / (settings.full_speed_km_per_h - settings.min_speed_km_per_h));
    return Clamp01(water * speed);
}

RoadSpray::RoadSpray(const RoadSpraySettings& settings) : settings_(settings) {}

void RoadSpray::Clear() {
    history_.clear();
    has_time_ = false;
}

void RoadSpray::Update(const double time_seconds, const std::vector<SprayVehicle>& vehicles) {
    if (has_time_) {
        if (std::abs(time_seconds - last_time_) <= kSameTimeSeconds) {
            return;  // the same frame again, e.g. while paused
        }
        if (time_seconds < last_time_ || time_seconds - last_time_ > settings_.max_sample_gap_seconds) {
            Clear();  // a seek: the history no longer leads up to this frame
        }
    }
    for (const auto& vehicle : vehicles) {
        std::deque<Sample>& samples = history_[vehicle.id];
        if (!samples.empty() && samples.back().wheels.size() != vehicle.wheels.size()) {
            samples.clear();  // another vehicle model under the same id
        }
        const float intensity = SprayIntensity(vehicle.water_film_mm, glm::length(vehicle.velocity), settings_);
        if (samples.empty()) {
            // A vehicle without history (the first frame, or right after a seek) is assumed to have driven on at its
            // current velocity for as long as the longest-lived particle, so its spray is there at once.
            const glm::vec3 travelled = glm::vec3(vehicle.velocity.x, vehicle.velocity.y, 0.0F) * settings_.max_lifetime_seconds;
            std::vector<SprayWheel> earlier = vehicle.wheels;
            for (SprayWheel& wheel : earlier) {
                wheel.contact -= travelled;
            }
            samples.push_back(Sample {time_seconds - settings_.max_lifetime_seconds, std::move(earlier), vehicle.velocity, intensity});
        }
        samples.push_back(Sample {time_seconds, vehicle.wheels, vehicle.velocity, intensity});
    }
    // Keep what the longest-lived particle needs: the samples back to its emission, and one before for interpolating.
    const double oldest_emission = time_seconds - settings_.max_lifetime_seconds;
    for (auto entry = history_.begin(); entry != history_.end();) {
        std::deque<Sample>& samples = entry->second;
        while (samples.size() > 1 && samples[1].time <= oldest_emission) {
            samples.pop_front();
        }
        if (samples.back().time < oldest_emission) {
            entry = history_.erase(entry);  // the vehicle left long enough ago that its spray is gone
        } else {
            ++entry;
        }
    }
    last_time_ = time_seconds;
    has_time_ = true;
}

std::vector<SprayParticle> RoadSpray::Particles(const double time_seconds, const glm::vec3& camera_position, const glm::vec3& wind) const {
    std::vector<SprayParticle> particles;
    for (const auto& [vehicle_id, samples] : history_) {
        if (samples.size() < 2) {
            continue;  // a vehicle seen once has not driven yet
        }
        for (std::size_t wheel = 0; wheel < samples.back().wheels.size(); ++wheel) {
            AppendWheelParticles(vehicle_id, wheel, samples, time_seconds, wind, particles);
        }
    }
    const auto distance_to_camera = [&camera_position](const SprayParticle& particle) { return glm::distance(particle.position, camera_position); };
    if (particles.size() > settings_.max_particles) {
        const auto nearest_end = particles.begin() + static_cast<std::ptrdiff_t>(settings_.max_particles);
        std::nth_element(particles.begin(), nearest_end, particles.end(),
                         [&](const SprayParticle& a, const SprayParticle& b) { return distance_to_camera(a) < distance_to_camera(b); });
        particles.erase(nearest_end, particles.end());
    }
    std::sort(particles.begin(), particles.end(), [&](const SprayParticle& a, const SprayParticle& b) { return distance_to_camera(a) > distance_to_camera(b); });
    return particles;
}

void RoadSpray::AppendWheelParticles(const std::uint64_t vehicle_id, const std::size_t wheel, const std::deque<Sample>& samples, const double time_seconds, const glm::vec3& wind,
                                     std::vector<SprayParticle>& particles) const {
    const double interval = 1.0 / settings_.particles_per_second;
    const double first_time = std::max(samples.front().time, time_seconds - settings_.max_lifetime_seconds);
    const double last_time = std::min(samples.back().time, time_seconds);
    if (last_time < first_time) {
        return;
    }
    const auto first_index = static_cast<std::int64_t>(std::ceil(first_time / interval));
    const auto last_index = static_cast<std::int64_t>(std::floor(last_time / interval));
    const glm::vec3 horizontal_wind(wind.x, wind.y, 0.0F);
    const float drag_time = settings_.drag_time_seconds;
    std::size_t segment = 0;
    for (std::int64_t index = first_index; index <= last_index; ++index) {
        const double emission_time = static_cast<double>(index) * interval;
        while (segment + 2 < samples.size() && samples[segment + 1].time < emission_time) {
            ++segment;
        }
        const Sample& before = samples[segment];
        const Sample& after = samples[segment + 1];
        if (before.wheels.size() <= wheel || after.wheels.size() <= wheel) {
            continue;
        }
        const double span = after.time - before.time;
        const auto blend = static_cast<float>(span > 0.0 ? std::min(1.0, std::max(0.0, (emission_time - before.time) / span)) : 1.0);
        const float intensity = (before.intensity + (blend * (after.intensity - before.intensity))) * before.wheels[wheel].share;
        const std::array<float, kRandomValues> random = ParticleRandoms(vehicle_id, wheel, index);
        if (!(random[0] < intensity)) {
            continue;  // emitted with the probability of the intensity
        }
        const float lifetime =
            settings_.max_lifetime_seconds * (settings_.min_lifetime_fraction + ((1.0F - settings_.min_lifetime_fraction) * random[1])) * (0.5F + (0.5F * intensity));
        const auto age = static_cast<float>(time_seconds - emission_time);
        if (age > lifetime) {
            continue;
        }
        const glm::vec3 velocity = glm::mix(before.velocity, after.velocity, blend);
        const glm::vec3 horizontal_velocity(velocity.x, velocity.y, 0.0F);
        const float speed = glm::length(horizontal_velocity);
        if (speed < kMinDirectionSpeed) {
            continue;
        }
        const glm::vec3 forward = horizontal_velocity / speed;
        const glm::vec3 left(-forward.y, forward.x, 0.0F);
        const SprayWheel& wheel_before = before.wheels[wheel];
        const glm::vec3 contact = glm::mix(wheel_before.contact, after.wheels[wheel].contact, blend) + (forward * (kAlongJitterMeters * ((2.0F * random[2]) - 1.0F))) +
                                  (left * (kAcrossJitterMeters * ((2.0F * random[3]) - 1.0F)));

        // Start velocity: carried along in the wake, spread outwards from the wheel, lifted by the tire.
        const float carry = settings_.wake_carry_min + ((settings_.wake_carry_max - settings_.wake_carry_min) * random[4]);
        const float sideways = settings_.sideways_m_per_s * (kOutwardShare + ((1.0F - kOutwardShare) * ((2.0F * random[5]) - 1.0F)));
        const float lift = std::min(settings_.max_lift_m_per_s, settings_.lift_per_speed * speed) * (kMinLiftShare + ((1.0F - kMinLiftShare) * random[6]));
        const glm::vec3 start_velocity = (horizontal_velocity * carry) + (left * (wheel_before.side * sideways));

        // Linear drag towards the wind: v(t) = w + (v0 - w) e^(-t/T), so x(t) = x0 + w t + (v0 - w) T (1 - e^(-t/T)). The
        // lift decays the same way, but more slowly, since the wake behind the vehicle carries the spray upwards; the
        // droplets settle at a constant speed.
        const float decay = 1.0F - std::exp(-age / drag_time);
        const glm::vec3 horizontal = contact + (horizontal_wind * age) + ((start_velocity - horizontal_wind) * (drag_time * decay));
        const float rise_time = settings_.rise_time_seconds;
        const float rise_decay = 1.0F - std::exp(-age / rise_time);
        const float height = (lift * rise_time * rise_decay) - (settings_.settling_m_per_s * (age - (rise_time * rise_decay)));

        // The turbulence of the wake swirls each particle around its path, more as the wake develops.
        const float swirl = settings_.turbulence_meters * (1.0F - std::exp(-age / settings_.turbulence_time_seconds)) * (0.5F + random[7]);
        const float frequency = kTwoPi * settings_.turbulence_frequency_hz;
        const auto wave = [&](const float factor_random, const float phase_random) {
            return std::sin((frequency * (kMinFrequencyFactor + (kFrequencyFactorRange * factor_random)) * age) + (kTwoPi * phase_random));
        };
        const glm::vec3 turbulence = swirl * glm::vec3(wave(random[8], random[9]), wave(random[9], random[10]), kVerticalSwirlShare * wave(random[10], random[8]));

        const float size = kMinSizeFactor + (kSizeFactorRange * random[11]);
        const float radius = std::min(settings_.max_radius_meters, size * (settings_.start_radius_meters + (settings_.growth_m_per_s * age)));
        const float z = contact.z + std::max(height + turbulence.z, kGroundClearanceShare * radius);

        // Thins out as it dissipates, slowly enough that the spray carried up by the wake stays visible.
        const float remaining = 1.0F - (age / lifetime);
        const float opacity = settings_.peak_opacity * intensity * (kMinOpacityFactor + random[12]) * std::min(1.0F, age / kFadeInSeconds) * std::pow(remaining, kFadeExponent);
        if (opacity < settings_.min_opacity) {
            continue;
        }
        particles.push_back(SprayParticle {glm::vec3(horizontal.x + turbulence.x, horizontal.y + turbulence.y, z), radius, std::min(1.0F, opacity), random[7]});
    }
}

}  // namespace vecosim::weather
