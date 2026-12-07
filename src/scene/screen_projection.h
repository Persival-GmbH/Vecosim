// SPDX-FileCopyrightText: 2026 Persival GmbH
// SPDX-License-Identifier: MPL-2.0

#ifndef VECOSIM_SCENE_SCREEN_PROJECTION_H_
#define VECOSIM_SCENE_SCREEN_PROJECTION_H_

#include <optional>

#include <glm/glm.hpp>

namespace vecosim::scene {

/**
 * @brief Projects a world point onto the screen, e.g. to place a text label at it.
 *
 * clip = projection * view * point; the normalized device coordinates (clip / w) are mapped onto the screen with the
 * origin in the top left corner and y pointing down, like widget coordinates. Pass the size in the unit the result is
 * wanted in: logical pixels for drawing with QPainter on a widget (the device pixel ratio does not change the
 * projection, since the aspect ratio of logical and device pixels is the same).
 *
 * @param clip_from_world Projection times view matrix.
 * @param world_point The point in the world.
 * @param screen_width Width of the view.
 * @param screen_height Height of the view.
 * @return The screen position, or no value if the point is behind the camera, outside the depth range (normalized
 *   device z outside [-1, 1]) or the view is empty.
 */
std::optional<glm::vec2> ProjectToScreen(const glm::mat4& clip_from_world, const glm::vec3& world_point, float screen_width, float screen_height);

/**
 * @brief Tells whether a screen position lies on the screen or within a margin around it.
 *
 * Points in front of the camera but far to its side, e.g. just beyond the near plane, project to positions far off the
 * screen. Anything drawn there is invisible, and QPainter on an OpenGL widget warns about paths beyond +/-32767 pixels,
 * so such positions are skipped. The margin keeps items that start off the screen but reach into it, like a label
 * whose anchor is just left of the view.
 *
 * @param screen_point The screen position, e.g. from ProjectToScreen().
 * @param screen_width Width of the view.
 * @param screen_height Height of the view.
 * @param margin Distance around the screen in which positions still count as near, in the unit of the screen size.
 * @return True if the position is finite and within the margin around the screen.
 */
bool IsNearScreen(const glm::vec2& screen_point, float screen_width, float screen_height, float margin);

}  // namespace vecosim::scene

#endif  // VECOSIM_SCENE_SCREEN_PROJECTION_H_
