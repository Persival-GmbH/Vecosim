// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_WEATHER_ROAD_SPRAY_H_
#define VECOSIM_WEATHER_ROAD_SPRAY_H_

#include <cstddef>
#include <cstdint>
#include <deque>
#include <map>
#include <vector>

#include <glm/glm.hpp>

namespace vecosim::weather {

/**
 * @struct RoadSpraySettings
 * @brief Tuning constants of the road spray. No OSI field provides them; they are chosen for the look.
 *
 * A vehicle emits spray only above a speed, and the amount grows with the water film on the road and with the speed
 * above that offset. The spray is carried along in the wake of the vehicle at first, then slowed down by the air towards
 * the wind, lifted by the tires and the wake, spread sideways and swirled by the turbulence of the wake, and it thins
 * out as it dissipates.
 */
struct RoadSpraySettings {
    float min_speed_km_per_h = 25.0F;       ///< Speed below which a vehicle emits no spray.
    float full_speed_km_per_h = 90.0F;      ///< Speed from which on the spray is at its densest.
    float water_film_scale_mm = 0.8F;       ///< Water film at which the spray reaches 63 % of its density (1 - 1/e).
    float particles_per_second = 400.0F;    ///< Particles one wheel emits per second at full intensity.
    float max_lifetime_seconds = 1.4F;      ///< Longest life of a particle, at full intensity.
    float min_lifetime_fraction = 0.4F;     ///< Shortest life of a particle as a fraction of the longest.
    float wake_carry_min = 0.5F;            ///< Least share of the vehicle velocity a particle starts with.
    float wake_carry_max = 0.75F;           ///< Largest share of the vehicle velocity a particle starts with.
    float drag_time_seconds = 0.35F;        ///< Time in which the air slows a particle down to 1/e of its speed relative to the wind.
    float max_lift_m_per_s = 10.0F;         ///< Largest upward speed the tires give the spray.
    float lift_per_speed = 0.36F;           ///< Upward speed per vehicle speed (both in m/s), up to the largest.
    float sideways_m_per_s = 1.5F;          ///< Speed of the sideways spread, outwards from the wheel.
    float rise_time_seconds = 0.3F;         ///< Time in which the lift decays to 1/e: the wake carries the spray up above the vehicle.
    float settling_m_per_s = 0.2F;          ///< Speed at which the droplets sink once they have lost their lift.
    float turbulence_meters = 0.9F;         ///< Swirl of a particle around its path once the turbulence of the wake has developed.
    float turbulence_time_seconds = 0.35F;  ///< Time in which the turbulence develops to 63 % (1 - 1/e).
    float turbulence_frequency_hz = 1.2F;   ///< Mean frequency of the swirl.
    float start_radius_meters = 0.25F;      ///< Radius of a fresh particle.
    float growth_m_per_s = 1.8F;            ///< Growth of the radius as the spray spreads out.
    float max_radius_meters = 2.8F;         ///< Largest radius of a particle.
    float peak_opacity = 0.12F;             ///< Opacity of a fresh particle at full intensity.
    float min_opacity = 0.003F;             ///< Particles fainter than this are left out.
    std::size_t max_particles = 20000;      ///< Most particles drawn; the ones nearest to the camera are kept.
    double max_sample_gap_seconds = 1.0;    ///< A longer gap between two frames (a seek or a stall) starts the spray anew.
};

/**
 * @struct SprayWheel
 * @brief A wheel that can throw up spray.
 */
struct SprayWheel {
    glm::vec3 contact {0.0F};  ///< Point where the wheel touches the road, in the OSI world frame.
    float side = 1.0F;         ///< +1 for a wheel on the left of the vehicle, -1 for one on the right: the spray spreads outwards.
    float share = 1.0F;        ///< Share of the full emission, in [0, 1]: front wheels throw up less, since the body catches much of it.
};

/**
 * @struct SprayVehicle
 * @brief A vehicle of one frame as far as the spray is concerned.
 */
struct SprayVehicle {
    std::uint64_t id = 0;            ///< OSI id of the moving object, which keeps its spray apart from that of others.
    std::vector<SprayWheel> wheels;  ///< Wheels that throw up spray.
    glm::vec3 velocity {0.0F};       ///< Velocity of the vehicle in the OSI world frame, in m/s.
    double water_film_mm = 0.0;      ///< Height of the water film on the road under the vehicle, in mm.
};

/**
 * @struct SprayParticle
 * @brief One soft, round puff of spray to draw.
 */
struct SprayParticle {
    glm::vec3 position {0.0F};  ///< Center in the OSI world frame.
    float radius = 0.0F;        ///< Radius in meters.
    float opacity = 0.0F;       ///< Opacity at the center, in (0, 1].
    float seed = 0.0F;          ///< Random value in [0, 1) that varies the ragged shape of the puff.
};

/**
 * @brief How dense the spray of a vehicle is, in [0, 1].
 *
 * The product of a water term, 1 - exp(-h / water_film_scale_mm) for the water film h, and a speed term that rises
 * linearly from 0 at min_speed_km_per_h to 1 at full_speed_km_per_h: the spray grows with the water film and with the
 * speed above an offset.
 *
 * @param water_film_mm The water film on the road in mm; not positive or not finite for a dry road.
 * @param speed_m_per_s The speed of the vehicle in m/s.
 * @param settings The tuning constants.
 * @return The intensity; 0 on a dry road or below the minimum speed.
 */
float SprayIntensity(double water_film_mm, float speed_m_per_s, const RoadSpraySettings& settings = {});

/**
 * @brief The road spray of the vehicles in a scene, as a function of the simulation time.
 *
 * Keeps a short history of every vehicle (where its wheels were, how fast it drove and how wet the road was), as long as
 * the longest-lived particle. The particles are derived from that history without any state of their own: every wheel
 * emits on a fixed lattice of emission times, a hash of the vehicle, the wheel and the lattice index decides whether a
 * particle is emitted (with the probability of the intensity at that time) and draws its random properties, and its
 * position follows in closed form from its age. So the same frame always shows the same spray, at any frame rate, while
 * pausing, and in both trace and live runs.
 *
 * A frame earlier than the last one, or one after a long gap (a seek), starts the spray anew. A vehicle without history
 * (in the first frame, after a seek, or when it appears) is assumed to have driven at its current velocity before, so
 * its spray is shown at once and the same frame looks the same whether it was reached by playing or by seeking.
 */
class RoadSpray {
   public:
    /// @brief Creates an empty spray with the given tuning constants.
    explicit RoadSpray(const RoadSpraySettings& settings = {});

    /**
     * @brief Records the vehicles of a frame.
     *
     * A frame at the time of the last one changes nothing (e.g. while paused). Vehicles whose wheels changed in number
     * start their spray anew.
     *
     * @param time_seconds Simulation time of the frame in seconds.
     * @param vehicles The vehicles of the frame; those not listed emit no more spray, and theirs fades out.
     */
    void Update(double time_seconds, const std::vector<SprayVehicle>& vehicles);

    /// @brief Forgets all spray, e.g. when another trace is loaded.
    void Clear();

    /**
     * @brief The particles of the spray at a time.
     *
     * @param time_seconds The simulation time, normally that of the last Update().
     * @param camera_position Position of the camera: the nearest particles are kept if there are too many, and the
     *   particles are sorted from far to near for blending.
     * @param wind Velocity of the wind in the OSI world frame in m/s, towards which the air slows the spray down.
     * @return The particles, from the farthest to the nearest.
     */
    [[nodiscard]] std::vector<SprayParticle> Particles(double time_seconds, const glm::vec3& camera_position, const glm::vec3& wind) const;

    /// @return The number of vehicles with a recorded history.
    [[nodiscard]] std::size_t TrackedVehicleCount() const { return history_.size(); }

   private:
    /// One recorded frame of a vehicle.
    struct Sample {
        double time = 0.0;
        std::vector<SprayWheel> wheels;
        glm::vec3 velocity {0.0F};
        float intensity = 0.0F;
    };

    /// Appends the particles one wheel of a vehicle emitted during the history to the list.
    void AppendWheelParticles(std::uint64_t vehicle_id, std::size_t wheel, const std::deque<Sample>& samples, double time_seconds, const glm::vec3& wind,
                              std::vector<SprayParticle>& particles) const;

    RoadSpraySettings settings_;
    std::map<std::uint64_t, std::deque<Sample>> history_;
    double last_time_ = 0.0;
    bool has_time_ = false;
};

}  // namespace vecosim::weather

#endif  // VECOSIM_WEATHER_ROAD_SPRAY_H_
