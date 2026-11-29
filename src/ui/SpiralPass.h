#pragma once

#include <vector>
#include "../core/ColourScience.h"
#include "GL.h"

namespace ms::ui
{
// Draws the spiral disc with a fragment shader: per pixel it evaluates the original's spiral
// mapping (FUN_1000b9f0) and samples the per-half-bin colour texture. Output is sRGB encoded
// exactly like the original's display LUT and clipped to an anti-aliased circle.
class SpiralPass
{
public:
    bool init();
    void shutdown();

    // colours: one RGBA16 texel per half-bin (12-bit values). Call when the frame changed.
    void upload (const std::vector<colour::RGB12>& colours, int fftSize);

    struct Params
    {
        float x, y, size;          // physical pixels, y from the top of the framebuffer
        int fbHeight;
        int fftSize;
        double sampleRate;
        double c0;
        int bandStyle;
        float edgePx;              // sharp-band AA width (physical px)
    };
    void draw (const Params&);

private:
    gl::GLuint program = 0, vao = 0, vbo = 0, tex = 0;
    int texHeight = 0;
    gl::GLint uColours = -1, uTexWidth = -1, uCutoff = -1, uBinPerHz = -1, uC0 = -1, uD = -1, uEdge = -1,
              uBandStyle = -1, uSizePx = -1;
    static constexpr int texWidth = 1024;
};
} // namespace ms::ui
