#include "SpiralGL.h"
#include "SpiralGeometry.h"

using namespace juce::gl;

namespace
{
    const char* const vertexShader = R"(#version 150
in vec2 aPos;
out vec2 vPos;
void main()
{
    vPos = aPos;
    gl_Position = vec4 (aPos, 0.0, 1.0);
}
)";

    // Same mapping as SpiralGeometry.h / FUN_1000b9f0 in the original.
    const char* const fragmentShader = R"(#version 150
uniform sampler2D uColours;   // RGBA16, one texel per half-bin, 12-bit linear values
uniform int   uTexWidth;
uniform int   uCutoff;        // first half-bin at or above 22 kHz
uniform float uBinPerHz;      // 2N / sr
uniform float uC0;            // C0 frequency
uniform float uD;             // pixels per turn
uniform float uEdge;          // sharp-band anti-alias width in pixels
uniform int   uBandStyle;     // 0 smooth, 1 sharp
in vec2 vPos;
out vec4 fragColour;

const float PI = 3.14159265358979;
const float TWO_PI = 6.28318530717959;

vec3 texel (int i)
{
    if (i < 0 || i >= uCutoff)
        return vec3 (0.0);
    return texelFetch (uColours, ivec2 (i % uTexWidth, i / uTexWidth), 0).rgb;
}

vec3 sampleBin (float bin)
{
    bin = max (bin, 0.0);
    float fl = floor (bin);
    float fr = bin - fl;
    int i0 = int (fl);
    return texel (i0) * (1.0 - fr) + texel (i0 + 1) * fr;
}

void main()
{
    vec2 p = vPos * 0.5;                         // -0.5..0.5, y up
    float theta = atan (-p.y, p.x) + 0.5 * PI;   // 0 at 12 o'clock, clockwise
    if (theta < 0.0)
        theta += TWO_PI;

    float t = length (p) / 0.046875 + 1.0 - theta / TWO_PI;
    float n = floor (t);
    float u = t - n;
    float a = abs (u - 0.5);

    if (uBandStyle == 1)
        a = max (0.0, (a * uD - (0.5 * uD - uEdge)) * 0.5 / uEdge);
    else
        a = (1.0 - cos (PI * a)) * 0.5;

    float bin = uC0 * exp2 (n + theta / TWO_PI) * uBinPerHz;
    vec3 c = sampleBin (bin) * (1.0 - a)
           + sampleBin (u >= 0.5 ? bin * 2.0 : bin * 0.5) * a;

    c = min (c * (65535.0 / 4095.0), vec3 (1.0));     // RGBA16 normalised -> 12-bit scale
    fragColour = vec4 (pow (c, vec3 (1.0 / 2.2)), 1.0);
}
)";
}

SpiralGL::SpiralGL (SpiralAudioProcessor& p, juce::OpenGLContext& c)
    : processor (p), context (c)
{
    auto& st = processor.getState();
    gainParam   = st.getRawParameterValue (ParamIDs::gain);
    decayParam  = st.getRawParameterValue (ParamIDs::decay);
    tuningParam = st.getRawParameterValue (ParamIDs::tuning);
    colourParam = st.getRawParameterValue (ParamIDs::colourMode);
    bandParam   = st.getRawParameterValue (ParamIDs::bandStyle);
    freezeParam = st.getRawParameterValue (ParamIDs::freeze);
}

void SpiralGL::setLayout (juce::Rectangle<int> sq, int w, int h) noexcept
{
    sqX.store (sq.getX());
    sqY.store (sq.getY());
    sqSize.store (sq.getWidth());
    edW.store (w);
    edH.store (h);
    idle.store (false);
}

SpiralAnalyzer::Settings SpiralGL::readSettings() const noexcept
{
    SpiralAnalyzer::Settings s;
    s.gain       = gainParam->load (std::memory_order_relaxed);
    s.decay      = decayParam->load (std::memory_order_relaxed);
    s.colourMode = (int) colourParam->load (std::memory_order_relaxed);
    s.freeze     = freezeParam->load (std::memory_order_relaxed) > 0.5f;
    return s;
}

void SpiralGL::newOpenGLContextCreated()
{
    program = std::make_unique<juce::OpenGLShaderProgram> (context);
    if (! program->addVertexShader (vertexShader)
        || ! program->addFragmentShader (fragmentShader)
        || ! program->link())
    {
        DBG ("Spiral shader error: " << program->getLastError());
        program.reset();
        failed.store (true);
        return;
    }

    const auto id = program->getProgramID();
    locColours   = glGetUniformLocation (id, "uColours");
    locTexWidth  = glGetUniformLocation (id, "uTexWidth");
    locCutoff    = glGetUniformLocation (id, "uCutoff");
    locBinPerHz  = glGetUniformLocation (id, "uBinPerHz");
    locC0        = glGetUniformLocation (id, "uC0");
    locD         = glGetUniformLocation (id, "uD");
    locEdge      = glGetUniformLocation (id, "uEdge");
    locBandStyle = glGetUniformLocation (id, "uBandStyle");
    locPos       = glGetAttribLocation (id, "aPos");

    GLint prevVao = 0, prevBuffer = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGetIntegerv (GL_ARRAY_BUFFER_BINDING, &prevBuffer);

    const GLfloat quad[] = { -1.0f, -1.0f, 1.0f, -1.0f, -1.0f, 1.0f, 1.0f, 1.0f };
    glGenVertexArrays (1, &vao);
    glBindVertexArray (vao);
    glGenBuffers (1, &vbo);
    glBindBuffer (GL_ARRAY_BUFFER, vbo);
    glBufferData (GL_ARRAY_BUFFER, sizeof (quad), quad, GL_STATIC_DRAW);
    if (locPos >= 0)
    {
        glEnableVertexAttribArray ((GLuint) locPos);
        glVertexAttribPointer ((GLuint) locPos, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    }

    glBindVertexArray ((GLuint) prevVao);
    glBindBuffer (GL_ARRAY_BUFFER, (GLuint) prevBuffer);

    glGenTextures (1, &texture);
    textureHeight = 0;
    textureDirty = true;
}

void SpiralGL::openGLContextClosing()
{
    if (texture != 0) glDeleteTextures (1, &texture);
    if (vbo != 0)     glDeleteBuffers (1, &vbo);
    if (vao != 0)     glDeleteVertexArrays (1, &vao);
    texture = vbo = vao = 0;
    program.reset();
}

void SpiralGL::uploadColours()
{
    const auto& cols = analyzer.getColours();
    const int n = analyzer.getFftSize();
    const int height = juce::jmax (1, n / textureWidth);

    glBindTexture (GL_TEXTURE_2D, texture);
    glPixelStorei (GL_UNPACK_ALIGNMENT, 4);

    if (height != textureHeight)
    {
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri (GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexImage2D (GL_TEXTURE_2D, 0, GL_RGBA16, textureWidth, height, 0,
                      GL_RGBA, GL_UNSIGNED_SHORT, cols.data());
        textureHeight = height;
    }
    else
    {
        glTexSubImage2D (GL_TEXTURE_2D, 0, 0, 0, textureWidth, height,
                         GL_RGBA, GL_UNSIGNED_SHORT, cols.data());
    }
}

void SpiralGL::renderOpenGL()
{
    const float scale = (float) context.getRenderingScale();
    const int fbW = juce::roundToInt ((float) edW.load() * scale);
    const int fbH = juce::roundToInt ((float) edH.load() * scale);

    glViewport (0, 0, fbW, fbH);
    glClearColor (0.0f, 0.0f, 0.0f, 1.0f);
    glClear (GL_COLOR_BUFFER_BIT);

    if (program == nullptr || sqSize.load() <= 0)
        return;

    if (analyzer.configure (processor.getAnalysisSampleRate()))
        textureDirty = true;

    const bool changed = analyzer.update (processor.getTap(), readSettings());
    idle.store (! changed, std::memory_order_relaxed);

    // Save the state JUCE relies on for its own component compositing pass.
    GLint prevVao = 0, prevProgram = 0, prevTex = 0, prevActive = 0;
    glGetIntegerv (GL_VERTEX_ARRAY_BINDING, &prevVao);
    glGetIntegerv (GL_CURRENT_PROGRAM, &prevProgram);
    glGetIntegerv (GL_ACTIVE_TEXTURE, &prevActive);
    glActiveTexture (GL_TEXTURE0);
    glGetIntegerv (GL_TEXTURE_BINDING_2D, &prevTex);

    if (changed || textureDirty)
    {
        uploadColours();
        textureDirty = false;
    }

    const int n = analyzer.getFftSize();
    const double sr = analyzer.getSampleRate();
    const float side = (float) sqSize.load() * scale;
    const int cutoff = juce::jmin (n - 1, (int) ((double) n * 44000.0 / sr + 0.5));

    program->use();
    glUniform1i (locColours, 0);
    glUniform1i (locTexWidth, textureWidth);
    glUniform1i (locCutoff, cutoff);
    glUniform1f (locBinPerHz, (float) (2.0 * n / sr));
    glUniform1f (locC0, (float) spiral::c0For (tuningParam->load (std::memory_order_relaxed)));
    glUniform1f (locD, side * (float) spiral::turnSpacing);
    glUniform1f (locEdge, juce::jmax (1.0f, scale));
    glUniform1i (locBandStyle, (int) bandParam->load (std::memory_order_relaxed));

    glBindTexture (GL_TEXTURE_2D, texture);
    glBindVertexArray (vao);
    glDisable (GL_BLEND);

    const int vx = juce::roundToInt ((float) sqX.load() * scale);
    const int vy = fbH - juce::roundToInt ((float) (sqY.load() + sqSize.load()) * scale);
    const int vs = juce::roundToInt (side);
    glViewport (vx, vy, vs, vs);
    glDrawArrays (GL_TRIANGLE_STRIP, 0, 4);

    // Restore.
    glViewport (0, 0, fbW, fbH);
    glBindVertexArray ((GLuint) prevVao);
    glBindTexture (GL_TEXTURE_2D, (GLuint) prevTex);
    glActiveTexture ((GLenum) prevActive);
    glUseProgram ((GLuint) prevProgram);
}
