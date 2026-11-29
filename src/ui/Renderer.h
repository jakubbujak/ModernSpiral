#pragma once

#include <array>
#include <cstdint>
#include <initializer_list>
#include <string>
#include <vector>
#include "GL.h"

namespace ms::ui
{
struct Color
{
    float r = 0, g = 0, b = 0, a = 1;
    static constexpr Color hex (uint32_t rgb, float alpha = 1.0f)
    {
        return { ((rgb >> 16) & 255) / 255.0f, ((rgb >> 8) & 255) / 255.0f, (rgb & 255) / 255.0f, alpha };
    }
    constexpr Color withAlpha (float al) const { return { r, g, b, al }; }
    Color mix (Color o, float t) const { return { r + (o.r - r) * t, g + (o.g - g) * t, b + (o.b - b) * t, a + (o.a - a) * t }; }
};

struct Rect
{
    float x = 0, y = 0, w = 0, h = 0;
    float cx() const { return x + w * 0.5f; }
    float cy() const { return y + h * 0.5f; }
    float right() const { return x + w; }
    float bottom() const { return y + h; }
    bool contains (float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
    Rect inset (float d) const { return { x + d, y + d, w - 2 * d, h - 2 * d }; }
    Rect offset (float dx, float dy) const { return { x + dx, y + dy, w, h }; }
};

// Gradient fill. dir = (0,0) with c0 != c1 means radial (centre -> edge).
struct Paint
{
    Color c0, c1;
    float dx = 0, dy = 1;
    Paint (Color c) : c0 (c), c1 (c) {}
    Paint (Color a, Color b, float gx = 0, float gy = 1) : c0 (a), c1 (b), dx (gx), dy (gy) {}
    static Paint radial (Color inner, Color outer) { return { inner, outer, 0, 0 }; }
};

// Compiles and links a GLSL program; attribute i is bound to location i. Returns 0 on failure.
gl::GLuint buildProgram (const char* vs, const char* fs, std::initializer_list<const char*> attribs);

enum class Align { Left, Centre, Right };
enum class FontWeight { Regular = 0, SemiBold = 1, Bold = 2, Black = 3 };

// Offscreen RGBA layer (premultiplied) used to cache static parts of the UI.
struct Layer { gl::GLuint fbo = 0, tex = 0; int w = 0, h = 0; };

// GPU vector renderer: every shape is an anti-aliased signed-distance quad drawn by one shader,
// text comes from an stb_truetype atlas. Coordinates are logical pixels (y down);
// begin() takes the logical->physical scale so everything stays crisp on HiDPI.
class Renderer
{
public:
    bool init();
    void shutdown();

    // Bakes the font atlas so text drawn at (base size * uiScale) maps 1:1 to physical pixels.
    // physicalPerLogical: display scale; uiScale: editor zoom relative to its base size.
    bool setScale (float physicalPerLogical, float uiScale);

    // Cached layers: render into a layer once, then composite it every frame (one quad).
    bool beginLayer (Layer& l);           // binds + clears the layer (resized to the framebuffer)
    void endLayer();                      // flushes and rebinds the window framebuffer
    void drawLayer (const Layer& l);      // composites a layer over the current target
    void deleteLayer (Layer& l);

    void begin (int fbWidth, int fbHeight);
    void flush();

    void rect (Rect r, float radius, const Paint& p);
    void rectStroke (Rect r, float radius, float width, const Paint& p);
    void shadow (Rect r, float radius, float blur, Color c);
    void circle (float cx, float cy, float radius, const Paint& p) { rect ({ cx - radius, cy - radius, 2 * radius, 2 * radius }, radius, p); }
    void circleShadow (float cx, float cy, float radius, float blur, Color c) { shadow ({ cx - radius, cy - radius, 2 * radius, 2 * radius }, radius, blur, c); }
    // Arc ring centred on (cx, cy): radius = centre line, angles in radians clockwise from 12 o'clock.
    void ring (float cx, float cy, float radius, float width, const Paint& p, float a0 = 0.0f, float a1 = 6.2831853f);
    // Alpha ramps from 0 at innerR to colour alpha at outerR (soft vignette ring).
    void vignette (float cx, float cy, float innerR, float outerR, Color c);
    void line (float x0, float y0, float x1, float y1, float width, Color c);

    float text (const std::string& s, float x, float y, float size, FontWeight w, Color c,
                Align align = Align::Left, float tracking = 0.0f);   // y = baseline; returns width
    float textWidth (const std::string& s, float size, FontWeight w, float tracking = 0.0f) const;
    // Vertically centred text inside a rect.
    void textIn (const std::string& s, Rect r, float size, FontWeight w, Color c, Align a, float tracking = 0.0f);

    float scale() const noexcept { return pxScale; }
    float bakedUiScale() const noexcept { return bakedUi; }

private:
    struct Vertex
    {
        float x, y;          // logical position
        float lx, ly;        // local coords (shape frame) or atlas uv for text
        float hw, hh;        // half size
        float radius, stroke, kind, feather;
        float a0, a1;
        float c0[4], c1[4];
        float gx, gy;
    };

    void quad (float cx, float cy, float hw, float hh, float margin, float angle,
               float radius, float stroke, float kind, float feather, float a0, float a1, const Paint& p);
    int faceIndex (float size, FontWeight w) const;

    std::vector<Vertex> verts;
    gl::GLuint program = 0, vao = 0, vbo = 0, atlas = 0;
    gl::GLint uViewport = -1, uAtlas = -1, uLayer = -1;
    int fbW = 0, fbH = 0;
    float pxScale = 1.0f, bakedScale = 0.0f, bakedUi = 0.0f;

    struct Glyph { float x0, y0, x1, y1, u0, v0, u1, v1, advance; };
    struct Face { float size; int weight; float ascent; std::array<Glyph, 96> glyphs; };
    std::vector<Face> faces;
};
} // namespace ms::ui
