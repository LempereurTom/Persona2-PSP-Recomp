#pragma once

#include <cstdint>
#include <vector>

namespace p2_psp::gpu {

// Multi-scale xBRZ (2x, 3x, 4x) edge-directed pixel-art scaler for RGBA8888
// images (red in the low byte, alpha in the high byte). Preserves transparency
// cleanly without dark halos and reconstructs smooth curved/diagonal contours
// across 2D sprites, portraits, UI icons, and low-res textures.
void upscale_xbrz(const std::uint32_t *src, int width, int height, int scale, std::vector<std::uint32_t> &dst);

} // namespace p2_psp::gpu
