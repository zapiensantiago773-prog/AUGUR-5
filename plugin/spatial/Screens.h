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
    std::array<bool, 128> held {};                   // the keys held down (MIDI or the screen's keyboard)
    std::uint32_t arpCount = 0;                      // how many steps the arpeggiator has played (wraps)
    int arpNote = -1;                                // the note of its last step
    float lfo2Phase = 0.0f;                          // LFO 2's free-running phase, 0..1
    double tempo = 120.0;                            // the host's tempo (120 when it gives none)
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

// The filter as set: cutoff, resonance, model, slope, mode and the high-pass after it.
struct FilterShape
{
    float cutoff = 1000.0f, reso = 0.0f, hpf = 10.0f;
    int model = 0, slope = 0, mode = 0;
    bool operator== (const FilterShape&) const = default;
    float gain (float hz) const; // the response's magnitude (passband 1)
};

// The filter's response at its settings, and behind it the harmonics of the notes that sound, as columns of rising
// grains at their own frequencies: faint where the oscillators make them, bright as far as the filter lets them through.
class FilterScreen final : public juce::Component, public Animated
{
public:
    FilterScreen (APVTS& state, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    FilterShape read() const;
    ParamLink cutoff, reso, model, slope, mode, hpf;
    const LiveState& live;
    FilterShape shown;
    float clock = 0.0f;
    bool wasSounding = false;
    GrainLayer grains;
};

// An ADSR's shape from its four knobs, and a dot that rides it with the keys: it starts on each key press, holds on
// the sustain while a key is down and falls with the release, timed by the knobs.
class EnvelopeScreen final : public juce::Component, public Animated
{
public:
    EnvelopeScreen (APVTS& state, const std::array<juce::String, 4>& ids, juce::Colour accent, const juce::String& name, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    std::array<ParamLink, 4> adsr;
    Accent role; // the section colour by role: it follows the theme
    juce::String name;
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

// LFO 2: two cycles of its wave, and a dot at its phase (the engine's free-running phase, or restarted by each key
// when it retriggers), with the wave and the rate (or the note it is synced to).
class LfoScreen final : public juce::Component, public Animated
{
public:
    LfoScreen (APVTS& state, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    float shape (int wave, double phase) const; // -1..1 at a phase counted in cycles
    ParamLink rate, wave, sync, retrig, division;
    const LiveState& live;
    int shownWave = -1, seenNoteOns = 0, cycle = 0;
    float phase = 0.0f, lastPhase = 0.0f, shownPhase = -1.0f;
    juce::String shownRate;
    PixelCache layer; // the screen and the wave; only the dot is drawn on every frame
};

// The modulation matrix as a map: every slot a line of light from its source (top) to its destination (bottom), as
// thick as its amount, warm for positive and cold for negative; a slot that cannot act is dashed and says why.
class MatrixScreen final : public juce::Component, public Animated
{
public:
    explicit MatrixScreen (APVTS& state);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    std::vector<ParamLink> links; // per slot: source, destination, amount; then LFO AMOUNT
    std::vector<float> shown;
    PixelCache layer; // the screen, the rails and their names (redrawn when the places in use change)
    juce::String layerKey;
};

// The arpeggiator's last sixteen steps as they played (each at its note, its gate length and its swing), the current
// one lit; while it is idle, the pattern its settings make over a C major chord.
class ArpScreen final : public juce::Component, public Animated
{
public:
    ArpScreen (APVTS& state, const LiveState& live);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    double stepSeconds() const;
    ParamLink on, mode, octaves, rate, gate, swing;
    const LiveState& live;
    std::array<int, 16> notes {};
    std::uint32_t seenCount = 0;
    int column = -1;
    float sinceStep = 1.0e3f;
    bool running = false;
    std::array<float, 6> shownSettings {};
    PixelCache layer; // the screen, its header and grid
    juce::String layerKey;
};

// A playable keyboard of five octaves: keys held (from MIDI or the mouse) sink and light from inside, the notes the
// voices play glow along their front edge. Lower on a key = louder.
class PianoKeys final : public juce::Component, public Animated
{
public:
    static constexpr int numOctaves = 5;
    PianoKeys (const LiveState& live, std::function<void (int note, float velocity, bool on)> send);
    void setLowestOctave (int octave); // C of this octave (C3 = 60) at the left
    int getLowestOctave() const noexcept { return lowestOctave; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    int firstNote() const noexcept { return (lowestOctave + 2) * 12; }
    juce::Rectangle<float> keyBounds (int note) const;
    void drawKey (juce::Graphics& g, int note, bool down, float glowLevel) const;
    int noteAt (juce::Point<float> p, float& velocity) const;
    static bool isBlack (int note) noexcept;

    const LiveState& live;
    std::function<void (int, float, bool)> send;
    int lowestOctave = 1, playing = -1;
    std::array<bool, 128> shownHeld {};
    std::array<float, 128> glow {};
    PixelCache bed; // every key at rest; the held and sounding ones are drawn over it
};

// The keyboard's range ("C1 - C6") between two arrows that shift it by an octave.
class OctaveScreen final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    explicit OctaveScreen (PianoKeys& keys);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void animate (float) override {}

private:
    PianoKeys& keys;
};

// Milliseconds spent per part of the horizon (stars, sun, sea, to image, drawn), summed: the bench reads it.
inline std::array<double, 5> horizonProfile {};

// The horizon on a glass screen, made of grains of light: a sea that rises where the output's frequencies are (the
// live spectrum along the front, over the Hz axis, receding toward the horizon), under a sun that sheds sparks with the level and lays a glittering path on the water.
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
    // Tools: what the screen shows now, per band (0..1, 30 Hz to 16 kHz on a log scale).
    const std::array<float, bins>& getSpectrum() const noexcept { return spectrum; }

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
    float quietFor = 0.0f;   // seconds of silence so far: past 2 s the horizon draws every second frame (D-063's rule)
    bool skipFrame = false;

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
