#include "Renderer.h"

#include <algorithm>
#include <cmath>
#include <cstring>

#define STB_RECT_PACK_IMPLEMENTATION
#include "stb_rect_pack.h"
#define STB_TRUETYPE_IMPLEMENTATION
#define STBTT_STATIC
#include "stb_truetype.h"

#include "EmbeddedFonts.h"

namespace ms::ui
{
using namespace ms::gl;

namespace
{
const char* const kVS = R"(#version 330 core
layout(location = 0) in vec2 aPos;
layout(location = 1) in vec2 aLocal;
layout(location = 2) in vec2 aHalf;
layout(location = 3) in vec4 aShape;
layout(location = 4) in vec2 aArc;
layout(location = 5) in vec4 aC0;
layout(location = 6) in vec4 aC1;
layout(location = 7) in vec2 aGrad;
uniform vec2 uViewport;
out vec2 vLocal; out vec2 vHalf; out vec4 vShape; out vec2 vArc; out vec4 vC0; out vec4 vC1; out vec2 vGrad;
void main()
{
    vLocal = aLocal; vHalf = aHalf; vShape = aShape; vArc = aArc; vC0 = aC0; vC1 = aC1; vGrad = aGrad;
    gl_Position = vec4 (aPos.x / uViewport.x * 2.0 - 1.0, 1.0 - aPos.y / uViewport.y * 2.0, 0.0, 1.0);
}
)";

const char* const kFS = R"(#version 330 core
in vec2 vLocal; in vec2 vHalf; in vec4 vShape; in vec2 vArc; in vec4 vC0; in vec4 vC1; in vec2 vGrad;
uniform sampler2D uAtlas;
uniform sampler2D uLayer;
out vec4 fragColour;
const float TWO_PI = 6.28318530718;

float sdRoundRect (vec2 p, vec2 b, float r)
{
    vec2 q = abs (p) - b + vec2 (r);
    return length (max (q, 0.0)) + min (max (q.x, q.y), 0.0) - r;
}

float hash (vec2 p) { return fract (sin (dot (p, vec2 (12.9898, 78.233))) * 43758.5453); }

void main()
{
    float kind = vShape.z;
    float aa = vShape.w;
    vec4 col;
    if (vGrad == vec2 (0.0))
        col = mix (vC0, vC1, clamp (length (vLocal) / max (vHalf.x, vHalf.y), 0.0, 1.0));
    else
        col = mix (vC0, vC1, clamp (dot (vLocal, vGrad) * 0.5 + 0.5, 0.0, 1.0));

    if (kind > 5.5)                         // cached layer (premultiplied)
    {
        fragColour = texture (uLayer, vLocal) * vC0.a;
        return;
    }
    if (kind > 2.5 && kind < 3.5)          // text
    {
        float a = texture (uAtlas, vLocal).r * col.a;
        fragColour = vec4 (col.rgb * a, a);
        return;
    }

    float d;
    float alpha;
    if (kind < 0.5)                         // filled rounded rect
    {
        d = sdRoundRect (vLocal, vHalf, vShape.x);
        alpha = clamp (0.5 - d / aa, 0.0, 1.0);
    }
    else if (kind < 1.5)                    // stroked rounded rect
    {
        float w = vShape.y;
        d = abs (sdRoundRect (vLocal, vHalf - vec2 (w * 0.5), max (vShape.x - w * 0.5, 0.0))) - w * 0.5;
        alpha = clamp (0.5 - d / aa, 0.0, 1.0);
    }
    else if (kind < 2.5)                    // ring / arc with round caps
    {
        float r = length (vLocal);
        float hw = vShape.y * 0.5;
        d = abs (r - vShape.x) - hw;
        if (vArc.y - vArc.x < TWO_PI - 0.001)
        {
            float ang = atan (vLocal.x, -vLocal.y);
            if (ang < 0.0) ang += TWO_PI;
            bool inside = (ang >= vArc.x && ang <= vArc.y) || (ang + TWO_PI >= vArc.x && ang + TWO_PI <= vArc.y);
            if (! inside)
            {
                vec2 p0 = vShape.x * vec2 (sin (vArc.x), -cos (vArc.x));
                vec2 p1 = vShape.x * vec2 (sin (vArc.y), -cos (vArc.y));
                d = min (length (vLocal - p0), length (vLocal - p1)) - hw;
            }
        }
        alpha = clamp (0.5 - d / aa, 0.0, 1.0);
    }
    else if (kind < 4.5)                    // soft shadow (aa = blur radius)
    {
        d = sdRoundRect (vLocal, vHalf, vShape.x);
        alpha = 1.0 - smoothstep (-aa, aa, d);
        alpha *= alpha;
    }
    else                                    // vignette ring: x = inner, y = outer radius
    {
        float r = length (vLocal);
        alpha = smoothstep (vShape.x, vShape.y, r) * (1.0 - clamp ((r - vShape.y) / aa, 0.0, 1.0));
    }

    float a = col.a * alpha;
    vec3 rgb = col.rgb + (hash (gl_FragCoord.xy) - 0.5) / 255.0;   // dither, no banding
    fragColour = vec4 (rgb * a, a);
}
)";

GLuint compile (GLenum type, const char* src)
{
    const GLuint s = f.CreateShader (type);
    f.ShaderSource (s, 1, &src, nullptr);
    f.CompileShader (s);
    GLint ok = 0;
    f.GetShaderiv (s, COMPILE_STATUS, &ok);
    if (! ok) { f.DeleteShader (s); return 0; }
    return s;
}

const char kFirstChar = 32;
} // namespace

GLuint buildProgram (const char* vs, const char* fs, std::initializer_list<const char*> attribs)
{
    const GLuint v = compile (VERTEX_SHADER, vs), fr = compile (FRAGMENT_SHADER, fs);
    if (! v || ! fr) return 0;
    const GLuint p = f.CreateProgram();
    f.AttachShader (p, v);
    f.AttachShader (p, fr);
    GLuint loc = 0;
    for (auto* a : attribs) f.BindAttribLocation (p, loc++, a);
    f.LinkProgram (p);
    f.DeleteShader (v);
    f.DeleteShader (fr);
    GLint ok = 0;
    f.GetProgramiv (p, LINK_STATUS, &ok);
    if (! ok) { f.DeleteProgram (p); return 0; }
    return p;
}

bool Renderer::init()
{
    program = buildProgram (kVS, kFS, { "aPos", "aLocal", "aHalf", "aShape", "aArc", "aC0", "aC1", "aGrad" });
    if (! program) return false;
    uViewport = f.GetUniformLocation (program, "uViewport");
    uAtlas = f.GetUniformLocation (program, "uAtlas");
    uLayer = f.GetUniformLocation (program, "uLayer");

    f.GenVertexArrays (1, &vao);
    f.BindVertexArray (vao);
    f.GenBuffers (1, &vbo);
    f.BindBuffer (ARRAY_BUFFER, vbo);
    const GLsizei stride = sizeof (Vertex);
    auto attr = [&] (GLuint i, GLint n, size_t off)
    {
        f.EnableVertexAttribArray (i);
        f.VertexAttribPointer (i, n, FLOAT, FALSE_, stride, reinterpret_cast<const void*> (off));
    };
    attr (0, 2, offsetof (Vertex, x));
    attr (1, 2, offsetof (Vertex, lx));
    attr (2, 2, offsetof (Vertex, hw));
    attr (3, 4, offsetof (Vertex, radius));
    attr (4, 2, offsetof (Vertex, a0));
    attr (5, 4, offsetof (Vertex, c0));
    attr (6, 4, offsetof (Vertex, c1));
    attr (7, 2, offsetof (Vertex, gx));
    f.BindVertexArray (0);

    f.GenTextures (1, &atlas);
    verts.reserve (4096);
    return true;
}

void Renderer::shutdown()
{
    if (atlas) f.DeleteTextures (1, &atlas);
    if (vbo) f.DeleteBuffers (1, &vbo);
    if (vao) f.DeleteVertexArrays (1, &vao);
    if (program) f.DeleteProgram (program);
    atlas = vbo = vao = program = 0;
}

bool Renderer::setScale (float s, float ui)
{
    pxScale = std::max (0.5f, s);
    ui = std::max (0.25f, ui);
    if (std::abs (pxScale - bakedScale) < 0.001f && std::abs (ui - bakedUi) < 0.001f && ! faces.empty())
        return true;

    // Base sizes used by the editor (at 100 % zoom); baked at size * ui so they are pixel exact.
    struct Want { float size; int weight; };
    static const Want wants[] = {
        { 7.5f, 1 }, { 8.5f, 1 }, { 9.5f, 1 }, { 10.5f, 1 }, { 11.5f, 1 }, { 12.5f, 1 },
        { 10.5f, 0 }, { 11.5f, 0 },
        { 10.5f, 2 }, { 12.5f, 2 }, { 15.0f, 2 }, { 18.0f, 2 },
        { 8.0f, 3 }, { 21.0f, 3 },
    };
    const unsigned char* ttf[4] = { fonts::interRegular, fonts::interSemiBold, fonts::interBold, fonts::interBlack };

    const float total = pxScale * ui;
    const int dim = total > 2.2f ? 4096 : (total > 1.1f ? 2048 : 1024);
    const unsigned oversample = total > 1.6f ? 1u : 2u;
    std::vector<unsigned char> bitmap ((size_t) dim * (size_t) dim, 0);

    stbtt_pack_context pc;
    if (! stbtt_PackBegin (&pc, bitmap.data(), dim, dim, 0, 1, nullptr))
        return false;
    stbtt_PackSetOversampling (&pc, oversample, 1);

    faces.clear();
    for (const auto& w : wants)
    {
        stbtt_packedchar pcs[96];
        const float px = w.size * ui * pxScale;
        if (! stbtt_PackFontRange (&pc, ttf[w.weight], 0, px, kFirstChar, 96, pcs))
            continue;

        stbtt_fontinfo info;
        stbtt_InitFont (&info, ttf[w.weight], stbtt_GetFontOffsetForIndex (ttf[w.weight], 0));
        int asc = 0, desc = 0, gap = 0;
        stbtt_GetFontVMetrics (&info, &asc, &desc, &gap);

        Face face;
        face.size = w.size * ui;
        face.weight = w.weight;
        face.ascent = (float) asc * stbtt_ScaleForPixelHeight (&info, px) / pxScale;
        for (int i = 0; i < 96; ++i)
        {
            float qx = 0, qy = 0;
            stbtt_aligned_quad q;
            stbtt_GetPackedQuad (pcs, dim, dim, i, &qx, &qy, &q, 0);
            face.glyphs[(size_t) i] = { q.x0 / pxScale, q.y0 / pxScale, q.x1 / pxScale, q.y1 / pxScale,
                                        q.s0, q.t0, q.s1, q.t1, pcs[i].xadvance / pxScale };
        }
        faces.push_back (face);
    }
    stbtt_PackEnd (&pc);

    f.BindTexture (TEXTURE_2D, atlas);
    f.PixelStorei (UNPACK_ALIGNMENT, 1);
    f.TexImage2D (TEXTURE_2D, 0, (GLint) R8, dim, dim, 0, RED, UNSIGNED_BYTE, bitmap.data());
    f.TexParameteri (TEXTURE_2D, TEXTURE_MIN_FILTER, (GLint) LINEAR);
    f.TexParameteri (TEXTURE_2D, TEXTURE_MAG_FILTER, (GLint) LINEAR);
    f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_S, (GLint) CLAMP_TO_EDGE);
    f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_T, (GLint) CLAMP_TO_EDGE);
    f.PixelStorei (UNPACK_ALIGNMENT, 4);
    bakedScale = pxScale;
    bakedUi = ui;
    return ! faces.empty();
}

void Renderer::begin (int w, int h)
{
    fbW = w;
    fbH = h;
    verts.clear();
}

void Renderer::flush()
{
    if (verts.empty() || ! program)
        return;
    f.Viewport (0, 0, fbW, fbH);
    f.Enable (BLEND);
    f.BlendFunc (ONE, ONE_MINUS_SRC_ALPHA);
    f.UseProgram (program);
    f.Uniform2f (uViewport, (float) fbW / pxScale, (float) fbH / pxScale);
    f.Uniform1i (uAtlas, 0);
    f.Uniform1i (uLayer, 1);
    f.ActiveTexture (TEXTURE0);
    f.BindTexture (TEXTURE_2D, atlas);
    f.BindVertexArray (vao);
    f.BindBuffer (ARRAY_BUFFER, vbo);
    f.BufferData (ARRAY_BUFFER, (GLsizeiptr) (verts.size() * sizeof (Vertex)), verts.data(), STREAM_DRAW);
    f.DrawArrays (TRIANGLES, 0, (GLsizei) verts.size());
    f.BindVertexArray (0);
    verts.clear();
}

void Renderer::quad (float cx, float cy, float hw, float hh, float margin, float angle, float radius, float stroke,
                     float kind, float feather, float a0, float a1, const Paint& p)
{
    const float ex = hw + margin, ey = hh + margin;
    const float cs = std::cos (angle), sn = std::sin (angle);
    float gx = 0, gy = 0;
    if (p.dx != 0.0f || p.dy != 0.0f)
    {
        // Map the gradient so local coords along `dir` span [-1, 1] across the shape.
        const float len = std::sqrt (p.dx * p.dx + p.dy * p.dy);
        const float ext = std::abs (p.dx / len) * hw + std::abs (p.dy / len) * hh;
        gx = p.dx / len / std::max (ext, 1e-3f);
        gy = p.dy / len / std::max (ext, 1e-3f);
    }
    const float lx[4] = { -ex, ex, ex, -ex }, ly[4] = { -ey, -ey, ey, ey };
    Vertex v[4];
    for (int i = 0; i < 4; ++i)
    {
        v[i].x = cx + lx[i] * cs - ly[i] * sn;
        v[i].y = cy + lx[i] * sn + ly[i] * cs;
        v[i].lx = lx[i]; v[i].ly = ly[i];
        v[i].hw = hw; v[i].hh = hh;
        v[i].radius = radius; v[i].stroke = stroke; v[i].kind = kind; v[i].feather = feather;
        v[i].a0 = a0; v[i].a1 = a1;
        std::memcpy (v[i].c0, &p.c0, sizeof (float) * 4);
        std::memcpy (v[i].c1, &p.c1, sizeof (float) * 4);
        v[i].gx = gx; v[i].gy = gy;
    }
    verts.insert (verts.end(), { v[0], v[1], v[2], v[0], v[2], v[3] });
}

bool Renderer::beginLayer (Layer& l)
{
    flush();
    if (l.fbo == 0 || l.w != fbW || l.h != fbH)
    {
        deleteLayer (l);
        f.GenTextures (1, &l.tex);
        f.ActiveTexture (TEXTURE1);
        f.BindTexture (TEXTURE_2D, l.tex);
        f.TexImage2D (TEXTURE_2D, 0, (GLint) RGBA8, fbW, fbH, 0, RGBA, UNSIGNED_BYTE, nullptr);
        f.TexParameteri (TEXTURE_2D, TEXTURE_MIN_FILTER, (GLint) NEAREST);
        f.TexParameteri (TEXTURE_2D, TEXTURE_MAG_FILTER, (GLint) NEAREST);
        f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_S, (GLint) CLAMP_TO_EDGE);
        f.TexParameteri (TEXTURE_2D, TEXTURE_WRAP_T, (GLint) CLAMP_TO_EDGE);
        f.ActiveTexture (TEXTURE0);
        f.GenFramebuffers (1, &l.fbo);
        f.BindFramebuffer (FRAMEBUFFER, l.fbo);
        f.FramebufferTexture2D (FRAMEBUFFER, COLOR_ATTACHMENT0, TEXTURE_2D, l.tex, 0);
        if (f.CheckFramebufferStatus (FRAMEBUFFER) != FRAMEBUFFER_COMPLETE)
        {
            f.BindFramebuffer (FRAMEBUFFER, 0);
            deleteLayer (l);
            return false;
        }
        l.w = fbW;
        l.h = fbH;
    }
    f.BindFramebuffer (FRAMEBUFFER, l.fbo);
    f.Viewport (0, 0, fbW, fbH);
    f.ClearColor (0, 0, 0, 0);
    f.Clear (COLOR_BUFFER_BIT);
    return true;
}

void Renderer::endLayer()
{
    flush();
    f.BindFramebuffer (FRAMEBUFFER, 0);
    f.Viewport (0, 0, fbW, fbH);
}

void Renderer::drawLayer (const Layer& l)
{
    if (! l.tex) return;
    flush();
    f.ActiveTexture (TEXTURE1);
    f.BindTexture (TEXTURE_2D, l.tex);
    f.ActiveTexture (TEXTURE0);
    const float W = (float) fbW / pxScale, H = (float) fbH / pxScale;
    Vertex v[4];
    const float px[4] = { 0, W, W, 0 }, py[4] = { 0, 0, H, H };
    const float u[4] = { 0, 1, 1, 0 }, t[4] = { 1, 1, 0, 0 };   // GL textures are bottom-up
    for (int i = 0; i < 4; ++i)
    {
        v[i] = {};
        v[i].x = px[i]; v[i].y = py[i]; v[i].lx = u[i]; v[i].ly = t[i];
        v[i].hw = 1; v[i].hh = 1; v[i].kind = 6; v[i].feather = 1;
        v[i].c0[3] = v[i].c1[3] = 1.0f;
    }
    verts.insert (verts.end(), { v[0], v[1], v[2], v[0], v[2], v[3] });
    flush();
}

void Renderer::deleteLayer (Layer& l)
{
    if (l.fbo) f.DeleteFramebuffers (1, &l.fbo);
    if (l.tex) f.DeleteTextures (1, &l.tex);
    l = {};
}

void Renderer::rect (Rect r, float radius, const Paint& p)
{
    const float aa = 1.0f / pxScale;
    quad (r.cx(), r.cy(), r.w * 0.5f, r.h * 0.5f, aa * 2, 0, std::min (radius, std::min (r.w, r.h) * 0.5f), 0, 0, aa, 0, 0, p);
}

void Renderer::rectStroke (Rect r, float radius, float width, const Paint& p)
{
    const float aa = 1.0f / pxScale;
    quad (r.cx(), r.cy(), r.w * 0.5f, r.h * 0.5f, aa * 2, 0, std::min (radius, std::min (r.w, r.h) * 0.5f), width, 1, aa, 0, 0, p);
}

void Renderer::shadow (Rect r, float radius, float blur, Color c)
{
    quad (r.cx(), r.cy(), r.w * 0.5f, r.h * 0.5f, blur * 1.5f, 0, radius, 0, 4, std::max (blur, 0.5f), 0, 0, Paint (c));
}

void Renderer::ring (float cx, float cy, float radius, float width, const Paint& p, float a0, float a1)
{
    const float aa = 1.0f / pxScale;
    const float ext = radius + width * 0.5f;
    if (a1 < a0) std::swap (a0, a1);
    quad (cx, cy, ext, ext, aa * 2, 0, radius, width, 2, aa, a0, a1, p);
}

void Renderer::vignette (float cx, float cy, float innerR, float outerR, Color c)
{
    const float aa = 1.0f / pxScale;
    quad (cx, cy, outerR, outerR, aa * 2, 0, innerR, outerR, 5, aa, 0, 0, Paint (c));
}

void Renderer::line (float x0, float y0, float x1, float y1, float width, Color c)
{
    const float dx = x1 - x0, dy = y1 - y0;
    const float len = std::sqrt (dx * dx + dy * dy);
    const float aa = 1.0f / pxScale;
    quad ((x0 + x1) * 0.5f, (y0 + y1) * 0.5f, len * 0.5f + width * 0.5f, width * 0.5f, aa * 2,
          std::atan2 (dy, dx), width * 0.5f, 0, 0, aa, 0, 0, Paint (c));
}

int Renderer::faceIndex (float size, FontWeight w) const
{
    int best = -1;
    float bestScore = 1e9f;
    for (size_t i = 0; i < faces.size(); ++i)
    {
        const float score = std::abs (faces[i].size - size) + (faces[i].weight == (int) w ? 0.0f : 100.0f);
        if (score < bestScore) { bestScore = score; best = (int) i; }
    }
    return best;
}

float Renderer::textWidth (const std::string& s, float size, FontWeight w, float tracking) const
{
    const int fi = faceIndex (size, w);
    if (fi < 0) return 0.0f;
    const auto& face = faces[(size_t) fi];
    const float k = size / face.size;
    float x = 0.0f;
    for (unsigned char ch : s)
    {
        const int gi = (ch >= 32 && ch < 128) ? ch - 32 : '?' - 32;
        x += face.glyphs[(size_t) gi].advance * k + tracking;
    }
    return s.empty() ? 0.0f : x - tracking;
}

float Renderer::text (const std::string& s, float x, float y, float size, FontWeight w, Color c, Align align, float tracking)
{
    const int fi = faceIndex (size, w);
    if (fi < 0) return 0.0f;
    const auto& face = faces[(size_t) fi];
    const float k = size / face.size;
    const float width = textWidth (s, size, w, tracking);
    if (align == Align::Centre) x -= width * 0.5f;
    else if (align == Align::Right) x -= width;

    // Snap the baseline to the physical pixel grid for crisp text.
    y = std::round (y * pxScale) / pxScale;
    x = std::round (x * pxScale) / pxScale;

    for (unsigned char ch : s)
    {
        const int gi = (ch >= 32 && ch < 128) ? ch - 32 : '?' - 32;
        const auto& g = face.glyphs[(size_t) gi];
        if (ch != ' ')
        {
            const float x0 = x + g.x0 * k, x1 = x + g.x1 * k, y0 = y + g.y0 * k, y1 = y + g.y1 * k;
            Vertex v[4];
            const float px[4] = { x0, x1, x1, x0 }, py[4] = { y0, y0, y1, y1 };
            const float u[4] = { g.u0, g.u1, g.u1, g.u0 }, t[4] = { g.v0, g.v0, g.v1, g.v1 };
            for (int i = 0; i < 4; ++i)
            {
                v[i] = {};
                v[i].x = px[i]; v[i].y = py[i]; v[i].lx = u[i]; v[i].ly = t[i];
                v[i].hw = 1; v[i].hh = 1; v[i].kind = 3; v[i].feather = 1;
                std::memcpy (v[i].c0, &c, sizeof (float) * 4);
                std::memcpy (v[i].c1, &c, sizeof (float) * 4);
            }
            verts.insert (verts.end(), { v[0], v[1], v[2], v[0], v[2], v[3] });
        }
        x += g.advance * k + tracking;
    }
    return width;
}

void Renderer::textIn (const std::string& s, Rect r, float size, FontWeight w, Color c, Align a, float tracking)
{
    const float capHeight = size * 0.727f;   // Inter cap height
    const float baseline = r.cy() + capHeight * 0.5f;
    const float x = a == Align::Left ? r.x : (a == Align::Right ? r.right() : r.cx());
    text (s, x, baseline, size, w, c, a, tracking);
}
} // namespace ms::ui
