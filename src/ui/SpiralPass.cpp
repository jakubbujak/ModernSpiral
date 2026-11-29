#include "SpiralPass.h"
#include "Renderer.h"

#include <algorithm>

namespace ms::ui
{
using namespace ms::gl;

namespace
{
const char* const kVS = R"(#version 330 core
layout(location = 0) in vec2 aPos;
out vec2 vPos;
void main() { vPos = aPos; gl_Position = vec4 (aPos, 0.0, 1.0); }
)";

const char* const kFS = R"(#version 330 core
uniform sampler2D uColours;   // RGBA16 texels: one per half-bin, 12-bit linear values
uniform int   uTexWidth;
uniform int   uCutoff;        // first half-bin >= 22 kHz
uniform float uBinPerHz;      // 2N / sr
uniform float uC0;            // C0 in Hz (A4 * 2^-57/12)
uniform float uD;             // pixels per turn
uniform float uEdge;          // sharp-band edge width (px)
uniform int   uBandStyle;     // 0 smooth, 1 sharp
uniform float uSizePx;        // disc diameter in px
in vec2 vPos;
out vec4 fragColour;
const float PI = 3.14159265358979;
const float TWO_PI = 6.28318530717959;

vec3 texel (int i)
{
    if (i < 0 || i >= uCutoff) return vec3 (0.0);
    return texelFetch (uColours, ivec2 (i % uTexWidth, i / uTexWidth), 0).rgb;
}
vec3 sampleBin (float bin)
{
    bin = max (bin, 0.0);
    float fl = floor (bin);
    int i0 = int (fl);
    float fr = bin - fl;
    return texel (i0) * (1.0 - fr) + texel (i0 + 1) * fr;
}
float srgb (float x) { return x < 0.0031308 ? x * 12.92 : 1.055 * pow (x, 1.0 / 2.4) - 0.055; }

void main()
{
    vec2 p = vPos * 0.5;                          // -0.5..0.5, y up
    float r = length (p);
    float cover = clamp ((0.5 - r) * uSizePx + 0.5, 0.0, 1.0);   // AA circle edge
    if (cover <= 0.0) discard;

    float theta = atan (-p.y, p.x) + 0.5 * PI;    // 0 at 12 o'clock, clockwise
    if (theta < 0.0) theta += TWO_PI;
    float t = r / 0.046875 + 1.0 - theta / TWO_PI;
    float n = floor (t);
    float u = t - n;
    float a = abs (u - 0.5);
    if (uBandStyle == 1)
        a = max (0.0, (a * uD - (0.5 * uD - uEdge)) * 0.5 / uEdge);
    else
        a = (1.0 - cos (PI * a)) * 0.5;

    float bin = uC0 * exp2 (n + theta / TWO_PI) * uBinPerHz;
    vec3 c = sampleBin (bin) * (1.0 - a) + sampleBin (u >= 0.5 ? bin * 2.0 : bin * 0.5) * a;
    c = min (c * (65535.0 / 4095.0), vec3 (1.0));
    vec3 o = vec3 (srgb (c.r), srgb (c.g), srgb (c.b));
    fragColour = vec4 (o * cover, cover);          // premultiplied
}
)";
} // namespace

bool SpiralPass::init()
{
    program = buildProgram (kVS, kFS, { "aPos" });
    if (! program) return false;
    uColours   = f.GetUniformLocation (program, "uColours");
    uTexWidth  = f.GetUniformLocation (program, "uTexWidth");
    uCutoff    = f.GetUniformLocation (program, "uCutoff");
    uBinPerHz  = f.GetUniformLocation (program, "uBinPerHz");
    uC0        = f.GetUniformLocation (program, "uC0");
    uD         = f.GetUniformLocation (program, "uD");
    uEdge      = f.GetUniformLocation (program, "uEdge");
    uBandStyle = f.GetUniformLocation (program, "uBandStyle");
    uSizePx    = f.GetUniformLocation (program, "uSizePx");

    const float quad[] = { -1, -1, 1, -1, -1, 1, 1, 1 };
    f.GenVertexArrays (1, &vao);
    f.BindVertexArray (vao);
    f.GenBuffers (1, &vbo);
    f.BindBuffer (ARRAY_BUFFER, vbo);
    f.BufferData (ARRAY_BUFFER, sizeof (quad), quad, STATIC_DRAW);
    f.EnableVertexAttribArray (0);
    f.VertexAttribPointer (0, 2, FLOAT, FALSE_, 0, nullptr);
    f.BindVertexArray (0);
    f.GenTextures (1, &tex);
    texHeight = 0;
    return true;
}

void SpiralPass::shutdown()
{
    if (tex) f.DeleteTextures (1, &tex);
    if (vbo) f.DeleteBuffers (1, &vbo);
    if (vao) f.DeleteVertexArrays (1, &vao);
    if (program) f.DeleteProgram (program);
    tex = vbo = vao = program = 0;
}

void SpiralPass::upload (const std::vector<colour::RGB12>& cols, int n)
{
    if (! tex || (int) cols.size() < n || n < texWidth) return;
    const int h = n / texWidth;
    f.ActiveTexture (TEXTURE0);
    f.BindTexture (TEXTURE_2D, tex);
    f.PixelStorei (UNPACK_ALIGNMENT, 4);
    if (h != texHeight)
    {
        f.TexParameteri (TEXTURE_2D, TEXTURE_MIN_FILTER, (GLint) NEAREST);
        f.TexParameteri (TEXTURE_2D, TEXTURE_MAG_FILTER, (GLint) NEAREST);
        f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_S, (GLint) CLAMP_TO_EDGE);
        f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_T, (GLint) CLAMP_TO_EDGE);
        f.TexImage2D (TEXTURE_2D, 0, (GLint) RGBA16, texWidth, h, 0, RGBA, UNSIGNED_SHORT, cols.data());
        texHeight = h;
    }
    else
    {
        f.TexSubImage2D (TEXTURE_2D, 0, 0, 0, texWidth, h, RGBA, UNSIGNED_SHORT, cols.data());
    }
}

void SpiralPass::draw (const Params& p)
{
    if (! program || texHeight == 0) return;
    const int cutoff = std::min (p.fftSize - 1, (int) ((double) p.fftSize * 44000.0 / p.sampleRate + 0.5));
    const int vs = (int) (p.size + 0.5f);
    f.Viewport ((int) (p.x + 0.5f), p.fbHeight - (int) (p.y + 0.5f) - vs, vs, vs);
    f.Enable (BLEND);
    f.BlendFunc (ONE, ONE_MINUS_SRC_ALPHA);
    f.UseProgram (program);
    f.Uniform1i (uColours, 0);
    f.Uniform1i (uTexWidth, texWidth);
    f.Uniform1i (uCutoff, cutoff);
    f.Uniform1f (uBinPerHz, (float) (2.0 * p.fftSize / p.sampleRate));
    f.Uniform1f (uC0, (float) p.c0);
    f.Uniform1f (uD, (float) vs * 0.046875f);
    f.Uniform1f (uEdge, p.edgePx);
    f.Uniform1i (uBandStyle, p.bandStyle);
    f.Uniform1f (uSizePx, (float) vs);
    f.ActiveTexture (TEXTURE0);
    f.BindTexture (TEXTURE_2D, tex);
    f.BindVertexArray (vao);
    f.DrawArrays (TRIANGLE_STRIP, 0, 4);
    f.BindVertexArray (0);
}
} // namespace ms::ui
