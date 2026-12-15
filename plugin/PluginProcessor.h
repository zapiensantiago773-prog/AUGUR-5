#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

#include "AudioTap.h"
#include "AuguryModel.h"
#include "Engine/SynthEngine.h"
#include "ParameterLayout.h"
#include "Presets.h"

class Augur5Processor final : public juce::AudioProcessor,
                              private juce::AsyncUpdater
{
public:
    // Bump when the saved-state layout changes; setStateInformation migrates older versions.
    // 2: effects rack order ("fxOrder") and the AUGURY corners.
    static constexpr int stateVersion = 2;

    Augur5Processor();
    ~Augur5Processor() override;

    void prepareToPlay (double sampleRate, int maximumExpectedSamplesPerBlock) override;
    void releaseResources() override {}
    bool isBusesLayoutSupported (const BusesLayout& layouts) const override;

    void processBlock (juce::AudioBuffer<float>&, juce::MidiBuffer&) override;
    using AudioProcessor::processBlock;

    juce::AudioProcessorEditor* createEditor() override;
    bool hasEditor() const override { return true; }

    const juce::String getName() const override { return JucePlugin_Name; }
    bool acceptsMidi() const override { return true; }
    bool producesMidi() const override { return false; }
    bool isMidiEffect() const override { return false; }
    double getTailLengthSeconds() const override { return 12.0; } // delay/reverb tails, so offline renders keep them

    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram (int) override {}
    const juce::String getProgramName (int) override { return {}; }
    void changeProgramName (int, const juce::String&) override {}

    void getStateInformation (juce::MemoryBlock& destData) override;
    void setStateInformation (const void* data, int sizeInBytes) override;

    juce::AudioProcessorValueTreeState& getParameters() noexcept { return parameters; }
    juce::UndoManager& getUndoManager() noexcept { return undoManager; }
    // UNDO / REDO restore the sound and the AUGURY bird together: no morph on the way (message thread).
    void undo();
    void redo();
    augur5::PresetManager& getPresets() noexcept { return presets; }
    float getVoiceLevel (int v) const noexcept { return engine->getVoiceLevel (v); }
    int getVoiceNote (int v) const noexcept { return engine->getVoiceNote (v); } // -1 = silent (displays)
    const augur::SynthEngine& getEngine() const noexcept { return *engine; }
    augur5::AuguryModel& getAugury() noexcept { return augury; }
    augur5::AudioTap& getAudioTap() noexcept { return audioTap; }

    // On-screen keyboard and wheels: queued lock-free, played at the start of the next block.
    void sendUiMidi (int status, int data1, int data2) noexcept
    {
        uiMidi.push (static_cast<juce::uint8> (status), static_cast<juce::uint8> (data1), static_cast<juce::uint8> (data2));
    }
    // What the performance strip shows (audio -> GUI, relaxed).
    float getBendShown() const noexcept { return bendShown.load (std::memory_order_relaxed); }
    float getModWheelShown() const noexcept { return modShown.load (std::memory_order_relaxed); }
    float getPressureShown() const noexcept { return pressureShown.load (std::memory_order_relaxed); }
    bool isKeyHeld (int note) const noexcept { return keyHeld[static_cast<size_t> (note & 127)].load (std::memory_order_relaxed); }
    bool isGateShown() const noexcept;

    // Effects rack order (a permutation of the eight units), saved with the session and in user presets.
    std::array<int, 8> getFxOrder() const noexcept;
    void setFxOrder (const std::array<int, 8>& order) noexcept;
    juce::String fxOrderToString() const;
    void fxOrderFromString (const juce::String& text); // empty or invalid = the default order

    // Editor size, persisted with the session.
    float getUiScale() const noexcept { return uiScale; }
    void setUiScale (float s) noexcept { uiScale = s; }
    bool isUiScaleChosen() const noexcept { return uiScaleChosen; }
    void setUiScaleChosen (bool chosen) noexcept { uiScaleChosen = chosen; }

    // After a preset or session change: charge the coupling capacitors for the new sound (~2 ms, with
    // processing briefly suspended), so the first note carries no DC step.
    void warmUpEngine();

    // A whole new sound (preset, session, AUGURY recall / omen), without clicks: the audio fades out (6 ms), the
    // settings are written in silence, the engine is warmed and the effects' tails cleared, the audio fades in.
    // Message thread.
    void changeSound (const std::function<void()>& apply);

private:
    void handleMidi (const juce::uint8* data, int numBytes) noexcept;
    void applySoundFade (juce::AudioBuffer<float>& buffer, int numSamples) noexcept; // audio thread
    void restoreState (const void* data, int sizeInBytes);                             // setStateInformation's work
    void fillSnapshot (bool withMorph = false) noexcept; // parameters + rack order -> snapshot (+ AUGURY on the audio thread)

    // Quality (oversampling) changes rebuild the voices: done off the audio thread with processing
    // suspended, or directly while the host renders offline (no deadline there).
    int wantedOversampling (bool offline) const noexcept;
    void configureEngine (double sampleRate, int oversampling);
    void handleAsyncUpdate() override;
    std::atomic<float>* qualityParam = nullptr;
    std::atomic<float>* offlineQualityParam = nullptr;

    juce::UndoManager undoManager;
    juce::AudioProcessorValueTreeState parameters;
    augur5::ParameterBinding binding;
    augur5::PresetManager presets;
    augur5::AuguryModel augury;
    // MORPH X / Y moved by the host or a controller: the blend goes into the parameters ~10 times a second.
    // The state that is not a parameter (the rack order, the AUGURY scene, the preset's name). When it changes, the
    // host is told the plugin state changed (VST3 setDirty): hosts that keep a plugin's state until they are told
    // otherwise (Ableton Live saving a set or an Instrument Rack) then save the new one (D-071). A restored session
    // or rack is not a change: it is remembered as seen.
    void noticeStateOutsideParameters();
    void rememberStateOutsideParameters();
    int seenAuguryRevision = -1;
    juce::String seenFxOrder, seenPresetName;
    juce::CriticalSection seenLock; // a host may restore a session from another thread than the timer's

    struct MorphMirror final : juce::Timer
    {
        explicit MorphMirror (Augur5Processor& p) : owner (p) {}
        void timerCallback() override
        {
            owner.augury.mirror();
            owner.noticeStateOutsideParameters();
        }
        Augur5Processor& owner;
    } morphMirror { *this };
    augur5::AudioTap audioTap;
    augur5::UiMidiQueue uiMidi;
    std::array<std::atomic<int>, 8> fxOrder;
    std::atomic<float> bendShown { 0.0f }, modShown { 0.0f }, pressureShown { 0.0f };
    std::atomic<bool> sustainShown { false };
    std::array<std::atomic<bool>, 128> keyHeld {};

    std::unique_ptr<augur::SynthEngine> engine;
    augur::SynthParams snapshot;
    float uiScale = 0.65f;
    bool uiScaleChosen = false;
    bool prepared = false;

    // changeSound(): idle -> fading out (audio thread) -> silent -> settings written -> fading in -> idle.
    enum : int { soundIdle, soundFadingOut, soundSilent, soundFadingIn };
    std::atomic<int> soundState { soundIdle };
    std::atomic<std::uint64_t> blocksProcessed { 0 }; // tells the message thread whether audio is running
    float soundGain = 1.0f, soundGainStep = 1.0f / 288.0f; // audio thread
    int hostBlockMs = 6;                                    // the host's block length, for changeSound()'s waits
    bool inSoundChange = false;                              // message thread

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Augur5Processor)
};
