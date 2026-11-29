#pragma once

#include <juce_opengl/juce_opengl.h>
#include "PluginProcessor.h"
#include "SpiralAnalyzer.h"

// GPU spiral renderer. It runs entirely on JUCE's OpenGL render thread:
//   1. pulls the latest audio window from the wait-free tap,
//   2. FFT + per-bin colours (SpiralAnalyzer, about 0.3 ms at N = 8192),
//   3. uploads N colours as a small texture (64 KB),
//   4. a fragment shader evaluates the spiral mapping for every pixel.
// The message thread (the host's UI thread) only triggers frames.
class SpiralGL final : public juce::OpenGLRenderer
{
public:
    SpiralGL (SpiralAudioProcessor& processor, juce::OpenGLContext& context);

    void newOpenGLContextCreated() override;
    void renderOpenGL() override;
    void openGLContextClosing() override;

    // Message thread: where the spiral square sits inside the editor (logical pixels).
    void setLayout (juce::Rectangle<int> spiralSquare, int editorWidth, int editorHeight) noexcept;

    // True while there is something new to show (the editor uses it to skip idle frames).
    bool wantsFrames() const noexcept { return ! idle.load (std::memory_order_relaxed); }

    bool hasFailed() const noexcept { return failed.load (std::memory_order_relaxed); }

private:
    void uploadColours();
    SpiralAnalyzer::Settings readSettings() const noexcept;

    SpiralAudioProcessor& processor;
    juce::OpenGLContext& context;
    SpiralAnalyzer analyzer;

    std::unique_ptr<juce::OpenGLShaderProgram> program;
    juce::uint32 vao = 0, vbo = 0, texture = 0;
    int textureHeight = 0;
    bool textureDirty = true;
    int locColours = -1, locTexWidth = -1, locCutoff = -1, locBinPerHz = -1,
        locC0 = -1, locD = -1, locEdge = -1, locBandStyle = -1, locPos = -1;

    std::atomic<int> sqX { 0 }, sqY { 0 }, sqSize { 0 }, edW { 0 }, edH { 0 };
    std::atomic<bool> idle { false }, failed { false };

    std::atomic<float>* gainParam;
    std::atomic<float>* decayParam;
    std::atomic<float>* tuningParam;
    std::atomic<float>* colourParam;
    std::atomic<float>* bandParam;
    std::atomic<float>* freezeParam;

    static constexpr int textureWidth = 1024;
};
