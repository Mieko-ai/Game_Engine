#pragma once

#include <glm/glm.hpp>

// ---------------------------------------------------------------------------
// Camera-relative rendering ("floating origin").
//
// At kilometre distances absolute world coordinates (~thousands) lose float32
// precision, which shows up as vertex jitter/wobble in the distance. To avoid it,
// all world geometry is rendered relative to a coarse origin that follows the camera
// in large discrete steps: geometry is uploaded as (worldPos - origin) and the view
// matrix is post-translated by (+origin) so the two cancel exactly — world positions
// stay correct while the numbers the GPU actually multiplies stay small.
//
// The origin is quantised to a coarse cell so it only jumps every CELL metres (not
// every frame), and CELL is a multiple of the chunk size (16) so chunk origins stay
// on an exact integer grid after subtraction — no fractional error near the camera.
//
// Every consumer that draws with the rebased view matrix MUST shift its world
// positions by -origin (chunks: uChunkOrigin; entities: instance worldPos; occlusion
// boxes). All consumers in a frame must use the SAME origin. Skybox is rotation-only
// (strips the view translation) → unaffected.
// ---------------------------------------------------------------------------
namespace renderRebase {

// 64 chunks. Must stay a multiple of CHUNK_SIZE (16); keep them in sync if that changes.
constexpr float CELL = 1024.0f;

// Quantise a camera world position down to the rebase grid (component-wise).
inline glm::vec3 originFor(const glm::vec3& camPos) {
    return glm::floor(camPos / CELL) * CELL;
}

} // namespace renderRebase
