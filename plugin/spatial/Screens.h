#pragma once

#include "Controls.h"

#include "../AudioTap.h"
#include "../Presets.h"

#include <juce_dsp/juce_dsp.h>

#include <array>

namespace augur5::spatial
{

// What the instrument is doing, read from the processor once per frame by the editor (the screens show only this and
// the parameters: nothing is simulated).
struct LiveState
{
    static constexpr int maxVoices = 16;
    int voiceCount = 5;                              // the VOICES parameter
    std::array<float, maxVoices> voiceLevel {};      // each voice's amplifier envelope, 0..1
    std::array<int, maxVoices> voiceNote {};         // the note each sounding voice plays, -1 when silent
    bool gate = false;                               // a key or the sustain pedal is down
    int noteOns = 0;                                 // counts key presses (an envelope restarts on each)
};

// A 4-pole low-pass with resonance k (0..4), passband normalised to 1.
float ladderGain (float hz, float cutoffHz, float k);

// Grains of light added up at the physical pixel size, shown as one image whose alpha follows the light (so it reads
// as light over a dark screen).
class GrainLayer
{
public:
    void prepare (int width, int height); // physical pixels; keeps the buffers when the size is unchanged
    void add (float px, float py, float radius, float r, float g, float b, float intensity); // physical pixels
    const juce::Image& render();          // tone-maps what was added, then clears it for the next frame

private:
    int w = 0, h = 0;
    std::vector<juce::uint16> light;
    std::vector<int> spanMin, spanMax;
    juce::Image image;
};

// The filter's response at the CUTOFF and RESONANCE knobs, and behind it the harmonics of the notes that sound, as
// columns of rising grains at their own frequencies: faint where the oscillators make them, bright as far as the
// filter lets them through.
class FilterScreen final : public juce::Component, public Animated
{
public:
    FilterScreen (APVTS& state, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    ParamLink cutoff, reso;
    const LiveState& live;
    float shownHz = 1000.0f, shownReso = 0.0f, clock = 0.0f;
    bool wasSounding = false;
    GrainLayer grains;
};

// An ADSR's shape from its four knobs, and a dot that rides it with the keys: it starts on each key press, holds on
// the sustain while a key is down and falls with the release, timed by the knobs.
class EnvelopeScreen final : public juce::Component, public Animated
{
public:
    EnvelopeScreen (APVTS& state, const std::array<juce::String, 4>& ids, juce::Colour accent, bool filterEnv, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    std::array<ParamLink, 4> adsr;
    Accent role; // the section colour by role: it follows the theme
    bool filterEnv;
    const LiveState& live;
    std::array<float, 4> shownShape { -1.0f, -1.0f, -1.0f, -1.0f };
    // The follower: stage 0 idle, 1 attack, 2 decay, 3 sustain, 4 release.
    int stage = 0, seenNoteOns = 0;
    float time = 0.0f, frac = 0.0f, level = 0.0f, releaseFrom = 0.0f;
    bool wasGate = false;
    int shownStage = -1;
    float shownFrac = 0.0f, shownLevel = 0.0f;
};

// One meter per voice (as many as the VOICES parameter), lit by its amplifier envelope, with the note it plays.
class VoiceMeters final : public juce::Component, public Animated
{
public:
    explicit VoiceMeters (const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    const LiveState& live;
    std::array<float, LiveState::maxVoices> shown {};
    std::array<int, LiveState::maxVoices> shownNote {};
    int shownCount = 0;
};

// The preset's name between two arrows (previous / next); the name opens the menu of sounds.
class PresetScreen final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    PresetScreen (augur5::PresetManager& presets, std::function<void()> openMenu);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    augur5::PresetManager& presets;
    std::function<void()> openMenu;
    juce::String shownName;
};

// Milliseconds spent per part of the horizon (stars, sun, sea, to image, drawn), summed: the bench reads it.
inline std::array<double, 5> horizonProfile {};

// The horizon on a glass screen, made of grains of light: a sea whose swell rises with the output's spectrum and
// rolls in from the horizon, under a sun that sheds sparks with the level and lays a glittering path on the water.
// WHITE: a day sea in ink on a pale sky. DARK: the night sea. NEON: a sunset of magenta and cyan over a lit grid.
// The output is analysed on the message thread (an FFT per frame); the picture is rendered on a thread of its own and
// the message thread only draws the finished frame.
class HorizonScreen final : public juce::Component, public Animated, private juce::Thread, private juce::AsyncUpdater
{
public:
    static constexpr int bins = 64;

    HorizonScreen (augur5::AudioTap& tap, std::function<double()> sampleRate);
    ~HorizonScreen() override;
    void paint (juce::Graphics&) override;
    void animate (float dt) override;
    // Tools: feed a spectrum instead of the audio (no thread is started while the screen is not on a desktop).
    void setTestSpectrum (const std::array<float, bins>& s)
    {
        testSpectrum = s;
        useTest = true;
    }

private:
    static constexpr int layers = 44, seaRows = 48, columns = 150; // layers: the spectrum's history
    using Row = std::array<float, bins>;

    // Everything one frame needs, copied from the message thread (the worker never reads the editor's state).
    struct Job
    {
        std::array<Row, layers> history {};
        int head = 0;
        float clock = 0.0f, acc = 0.0f, level = 0.0f;
        Theme theme;
        bool reducedMotion = false;
        float width = 0.0f, height = 0.0f, scale = 1.0f;
    };

    // The grains add up as light in a buffer at the screen's physical pixel size, shown as one image.
    struct Field
    {
        int w = 0, h = 0;
        ThemeId themeId = ThemeId::white;
        std::vector<juce::uint16> light;         // RGB: the moving grains of this frame, 4096 per unit (may pass 1 where they pile up)
        std::vector<juce::uint8> still0, still1; // the still scene as bytes with the level at 0 and at 1
        std::vector<int> spanMin, spanMax;     // per row, the pixels the grains touched this frame
        std::vector<int> litMin, litMax;       // per row, the pixels the level brightens
    };

    void analyse (float dt);
    Job makeJob (float scale) const;
    void renderField (const Job& job, juce::Image& target);
    void run() override;
    void handleAsyncUpdate() override { repaint(); }
    static float rowPeriod (bool reduced) { return reduced ? 1.0f / 5.0f : 1.0f / 24.0f; } // seconds per row of land

    augur5::AudioTap& tap;
    std::function<double()> sampleRate;

    // Analysis (message thread).
    static constexpr int fftOrder = 11, fftSize = 1 << fftOrder;
    juce::dsp::FFT fft { fftOrder };
    juce::dsp::WindowingFunction<float> window { static_cast<size_t> (fftSize), juce::dsp::WindowingFunction<float>::hann };
    std::array<float, static_cast<size_t> (fftSize)> ring {};
    int ringPos = 0;
    std::array<float, static_cast<size_t> (fftSize) * 2> fftData {};
    std::array<float, 4096> pullBuffer {};
    Row spectrum {};
    Row testSpectrum {};
    bool useTest = false;
    std::array<Row, layers> history {};
    int head = 0;
    float clockNow = 0.0f, levelNow = 0.0f, acc = 0.0f; // the message thread's; a job carries copies to the worker
    float paintScale = 1.0f; // the physical pixel scale the last paint ran at (message thread)

    // Rendering: the worker draws into `back` and swaps it with `front`; paint draws `front` under the same lock, so
    // the worker never writes the picture being drawn.
    Field field;
    juce::Image front, back;
    juce::CriticalSection imageLock, jobLock;
    Job pending;
    bool hasPending = false;
    juce::WaitableEvent wake;
};

} // namespace augur5::spatial
