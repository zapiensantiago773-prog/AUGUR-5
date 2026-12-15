#include "PluginProcessor.h"
#include "Util/MidiValues.h"
#include "spatial/SpatialEditor.h"
#include "LegacyEffects.h"
#include "Parameters.h"

Augur5Processor::Augur5Processor()
    : AudioProcessor (BusesProperties().withOutput ("Output", juce::AudioChannelSet::stereo(), true)),
      parameters (*this, &undoManager, "AUGUR5", augur5::createParameterLayout()),
      binding (parameters),
      presets (parameters),
      augury (parameters),
      engine (std::make_unique<augur::SynthEngine>())
{
    for (size_t i = 0; i < fxOrder.size(); ++i)
        fxOrder[i].store (static_cast<int> (i));
    // User presets carry the rack order; factory sounds use the default one.
    presets.saveFxOrder = [this] { return fxOrderToString(); };
    presets.loadFxOrder = [this] (const juce::String& text) { fxOrderFromString (text); };
    presets.saveAugury = [this] { return augury.filledCount() > 0 ? augury.toTree() : juce::ValueTree(); };
    presets.loadAugury = [this] (const juce::ValueTree& scene) { augury.fromTree (scene); };
    // A fresh instance opens on the showcase patch, not a bare init sound.
    presets.loadFactory (presets.findFactory ("Warm Horizon"));
    presets.onPresetLoaded = [this] { warmUpEngine(); };
    presets.soundChange = [this] (const std::function<void()>& apply) { changeSound (apply); };
    augury.soundChange = [this] (const std::function<void()>& apply) { changeSound (apply); };
    augury.setBindingSlots ([this] (const juce::String& id) { return binding.slotOf (id); });
    rememberStateOutsideParameters();
    morphMirror.startTimerHz (10);
    undoManager.clearUndoHistory();
    qualityParam = parameters.getRawParameterValue (augur5::params::quality);
    offlineQualityParam = parameters.getRawParameterValue (augur5::params::offline_quality);
}

Augur5Processor::~Augur5Processor()
{
    morphMirror.stopTimer();
    cancelPendingUpdate();
}

int Augur5Processor::wantedOversampling (bool offline) const noexcept
{
    int q = juce::roundToInt (qualityParam->load (std::memory_order_relaxed));
    if (offline && juce::roundToInt (offlineQualityParam->load (std::memory_order_relaxed)) == 1)
        q = 2; // DIVINE for the render
    return augur::SynthEngine::oversamplingFor (q, getSampleRate() > 0.0 ? getSampleRate() : 48000.0);
}

void Augur5Processor::configureEngine (double sampleRate, int oversampling)
{
    engine->prepare (sampleRate, augur::SynthEngine::defaultUnitSeed, oversampling);
    fillSnapshot();
    engine->setParams (snapshot);
    engine->warmUp();
    setLatencySamples (engine->getLatencySamples());
}

void Augur5Processor::handleAsyncUpdate()
{
    if (! prepared)
        return;
    const int wanted = wantedOversampling (isNonRealtime());
    if (wanted == engine->getOversampling())
        return;
    suspendProcessing (true);
    configureEngine (getSampleRate(), wanted);
    suspendProcessing (false);
}


bool Augur5Processor::isBusesLayoutSupported (const BusesLayout& layouts) const
{
    const auto out = layouts.getMainOutputChannelSet();
    return out == juce::AudioChannelSet::mono() || out == juce::AudioChannelSet::stereo();
}

void Augur5Processor::prepareToPlay (double sampleRate, int samplesPerBlock)
{
    hostBlockMs = juce::jmax (1, static_cast<int> (std::ceil (1000.0 * juce::jmax (1, samplesPerBlock) / sampleRate)));
    // Latency (BLEP kernels + decimators) is reported so hosts can align us with other tracks.
    int q = juce::roundToInt (qualityParam->load());
    if (isNonRealtime() && juce::roundToInt (offlineQualityParam->load()) == 1)
        q = 2;
    configureEngine (sampleRate, augur::SynthEngine::oversamplingFor (q, sampleRate));
    soundGainStep = static_cast<float> (1.0 / (0.006 * sampleRate));
    soundGain = 1.0f;
    soundState.store (soundIdle);
    prepared = true;
}

void Augur5Processor::processBlock (juce::AudioBuffer<float>& buffer, juce::MidiBuffer& midi)
{
    juce::ScopedNoDenormals noDenormals;

    const int numSamples = buffer.getNumSamples();
    const int numChannels = buffer.getNumChannels();
    if (numChannels == 0)
        return;

    // Quality changed (or the host switched between realtime and offline rendering).
    if (const int wanted = wantedOversampling (isNonRealtime()); wanted != engine->getOversampling())
    {
        if (isNonRealtime())
            configureEngine (getSampleRate(), wanted); // offline: no deadline, switch right here
        else
            triggerAsyncUpdate();
    }

    fillSnapshot (true);
    engine->setParams (snapshot);

    if (auto* ph = getPlayHead())
    {
        if (const auto pos = ph->getPosition())
            engine->setTransport (pos->getBpm().orFallback (120.0), pos->getIsPlaying(), pos->getPpqPosition().orFallback (0.0));
    }
    else
    {
        engine->setTransport (120.0, false, 0.0);
    }

    float* left = buffer.getWritePointer (0);
    float* right = numChannels > 1 ? buffer.getWritePointer (1) : nullptr;

    const auto render = [&] (int start, int count) {
        if (right != nullptr)
        {
            engine->process (left + start, right + start, count);
        }
        else
        {
            // Mono: process in small stack chunks, then fold to one channel.
            float tmp[256];
            for (int done = 0; done < count;)
            {
                const int n = juce::jmin (256, count - done);
                engine->process (left + start + done, tmp, n);
                for (int i = 0; i < n; ++i)
                    left[start + done + i] = 0.5f * (left[start + done + i] + tmp[i]);
                done += n;
            }
        }
    };

    // The on-screen keyboard and wheels play at the start of the block.
    uiMidi.drain ([this] (const juce::uint8* data, int numBytes) { handleMidi (data, numBytes); });

    // Sample-accurate MIDI: render up to each event, then apply it.
    int position = 0;
    for (const auto metadata : midi)
    {
        const int eventPosition = juce::jlimit (0, numSamples, metadata.samplePosition);
        if (eventPosition > position)
        {
            render (position, eventPosition - position);
            position = eventPosition;
        }
        handleMidi (metadata.data, metadata.numBytes);
    }
    if (position < numSamples)
        render (position, numSamples - position);

    for (int ch = 2; ch < numChannels; ++ch)
        buffer.clear (ch, 0, numSamples);

    applySoundFade (buffer, numSamples);
    blocksProcessed.fetch_add (1, std::memory_order_relaxed);
    audioTap.push (buffer.getArrayOfReadPointers(), juce::jmin (2, numChannels), numSamples); // the horizon
}

void Augur5Processor::applySoundFade (juce::AudioBuffer<float>& buffer, int numSamples) noexcept
{
    const int state = soundState.load (std::memory_order_acquire);
    if (state == soundIdle && soundGain >= 1.0f)
        return;
    const bool down = state == soundFadingOut || state == soundSilent;
    const int channels = juce::jmin (2, buffer.getNumChannels());
    for (int i = 0; i < numSamples; ++i)
    {
        soundGain = down ? juce::jmax (0.0f, soundGain - soundGainStep) : juce::jmin (1.0f, soundGain + soundGainStep);
        const float g = 0.5f - 0.5f * std::cos (juce::MathConstants<float>::pi * soundGain); // raised cosine
        for (int ch = 0; ch < channels; ++ch)
            buffer.getWritePointer (ch)[i] *= g;
    }
    // Only this thread's own transitions; the message thread may have moved on meanwhile.
    int expected = soundFadingOut;
    if (soundGain <= 0.0f)
        soundState.compare_exchange_strong (expected, soundSilent);
    expected = soundFadingIn;
    if (soundGain >= 1.0f)
        soundState.compare_exchange_strong (expected, soundIdle);
}

void Augur5Processor::changeSound (const std::function<void()>& apply)
{
    if (inSoundChange)
    {
        apply(); // nested (a load inside a session restore): one fade covers both
        return;
    }
    inSoundChange = true;

    // Fade out, if the audio is running (it advances its block counter within a few milliseconds).
    // The waits follow the host's block length (a 2048-sample block lasts 43 ms at 48 kHz).
    bool running = false;
    if (prepared)
    {
        const auto before = blocksProcessed.load();
        const int detect = 2 * hostBlockMs + 5, limit = juce::jmax (60, 3 * hostBlockMs + 10);
        soundState.store (soundFadingOut);
        for (int waited = 0; waited < limit; ++waited)
        {
            running = running || blocksProcessed.load() != before;
            if (soundState.load() == soundSilent || (! running && waited >= detect))
                break;
            juce::Thread::sleep (1);
        }
    }

    {
        const augur5::AuguryModel::ScopedNoMorph still (augury); // a new sound and its bird, no morph
        apply(); // in silence
    }

    inSoundChange = false;
    if (prepared)
    {
        suspendProcessing (true);
        fillSnapshot();
        engine->setParams (snapshot);
        engine->warmUp();
        engine->clearTails();
        // The new sound fades in inside the engine, ahead of the decimators and the effects (their delay lines must
        // fill with the fade, or the first echo of the new sound comes in as a step); the output is back at full
        // level at once.
        engine->beginFadeIn();
        soundGain = 1.0f;
        soundState.store (soundIdle);
        suspendProcessing (false);
        return;
    }
    soundState.store (soundIdle);
    soundGain = 1.0f;
}

void Augur5Processor::fillSnapshot (bool withMorph) noexcept
{
    // On the audio thread, MORPH X / Y moved by the host or a controller play their blend from this block on, before
    // the editor has written it into the parameters (offline renders included).
    if (const auto morph = withMorph ? augury.audioOverride() : augur5::AuguryModel::Values {}; morph.count > 0)
    {
        const augur5::ParameterBinding::Override o { morph.slots, morph.plain, morph.count };
        binding.fill (snapshot, &o);
    }
    else
    {
        binding.fill (snapshot);
    }
    for (size_t i = 0; i < fxOrder.size(); ++i)
        snapshot.fx.order[i] = fxOrder[i].load (std::memory_order_relaxed);
}

bool Augur5Processor::isGateShown() const noexcept
{
    if (sustainShown.load (std::memory_order_relaxed))
        return true;
    for (const auto& k : keyHeld)
        if (k.load (std::memory_order_relaxed))
            return true;
    return false;
}

std::array<int, 8> Augur5Processor::getFxOrder() const noexcept
{
    std::array<int, 8> order {};
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = fxOrder[i].load (std::memory_order_relaxed);
    return order;
}

void Augur5Processor::setFxOrder (const std::array<int, 8>& order) noexcept
{
    // Only a permutation of 0..7 reaches the audio thread.
    std::array<bool, 8> seen {};
    for (const int v : order)
    {
        if (v < 0 || v > 7 || seen[static_cast<size_t> (v)])
            return;
        seen[static_cast<size_t> (v)] = true;
    }
    for (size_t i = 0; i < order.size(); ++i)
        fxOrder[i].store (order[i], std::memory_order_relaxed);
}

juce::String Augur5Processor::fxOrderToString() const
{
    juce::StringArray parts;
    for (const int v : getFxOrder())
        parts.add (juce::String (v));
    return parts.joinIntoString (" ");
}

void Augur5Processor::fxOrderFromString (const juce::String& text)
{
    const auto parts = juce::StringArray::fromTokens (text, " ", "");
    std::array<int, 8> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    setFxOrder (order);
    if (parts.size() != 8)
        return;
    for (size_t i = 0; i < order.size(); ++i)
        order[i] = parts[static_cast<int> (i)].getIntValue();
    setFxOrder (order); // ignored unless it is a permutation of the eight units
}

void Augur5Processor::handleMidi (const juce::uint8* data, int numBytes) noexcept
{
    if (numBytes < 2)
        return;

    const int status = data[0] & 0xF0;
    const int d1 = data[1];
    const int d2 = numBytes > 2 ? data[2] : 0;

    const auto releaseAllKeys = [this] {
        for (auto& k : keyHeld)
            k.store (false, std::memory_order_relaxed);
    };
    switch (status)
    {
        case 0x90:
            keyHeld[static_cast<size_t> (d1 & 127)].store (d2 > 0, std::memory_order_relaxed);
            if (d2 > 0)
                engine->noteOn (d1, static_cast<float> (d2) / 127.0f);
            else
                engine->noteOff (d1);
            break;
        case 0x80:
            keyHeld[static_cast<size_t> (d1 & 127)].store (false, std::memory_order_relaxed);
            engine->noteOff (d1);
            break;
        case 0xA0: engine->setPolyPressure (d1, static_cast<float> (d2) / 127.0f); break;
        case 0xD0:
            pressureShown.store (static_cast<float> (d1) / 127.0f, std::memory_order_relaxed);
            engine->setChannelPressure (static_cast<float> (d1) / 127.0f);
            break;
        case 0xE0:
        {
            const float bend = augur::pitchBendFromMidi (d2 << 7 | d1);
            bendShown.store (bend, std::memory_order_relaxed);
            engine->setPitchBend (bend);
            break;
        }
        case 0xB0:
            switch (d1)
            {
                case 1:
                    modShown.store (static_cast<float> (d2) / 127.0f, std::memory_order_relaxed);
                    engine->setModWheel (static_cast<float> (d2) / 127.0f);
                    break;
                case 64:
                    sustainShown.store (d2 >= 64, std::memory_order_relaxed);
                    engine->setSustain (d2 >= 64);
                    break;
                case 120:
                    releaseAllKeys();
                    engine->allSoundOff();
                    break;
                case 121:
                    modShown.store (0.0f, std::memory_order_relaxed);
                    bendShown.store (0.0f, std::memory_order_relaxed);
                    sustainShown.store (false, std::memory_order_relaxed);
                    engine->setModWheel (0.0f);
                    engine->setPitchBend (0.0f);
                    engine->setSustain (false);
                    break;
                case 123:
                    releaseAllKeys();
                    engine->allNotesOff();
                    break;
                default: break;
            }
            break;
        default: break;
    }
}

void Augur5Processor::undo()
{
    const augur5::AuguryModel::ScopedNoMorph still (augury);
    undoManager.undo();
}

void Augur5Processor::redo()
{
    const augur5::AuguryModel::ScopedNoMorph still (augury);
    undoManager.redo();
}

void Augur5Processor::getStateInformation (juce::MemoryBlock& destData)
{
    auto state = parameters.copyState();
    state.setProperty ("stateVersion", stateVersion, nullptr);
    state.setProperty ("presetName", presets.getCurrentName(), nullptr);
    state.setProperty ("uiScale", uiScale, nullptr);
    state.setProperty ("uiScaleChosen", uiScaleChosen, nullptr);
    state.setProperty ("fxOrder", fxOrderToString(), nullptr);
    for (auto old = state.getChildWithName ("AUGURY"); old.isValid(); old = state.getChildWithName ("AUGURY"))
        state.removeChild (old, nullptr);
    state.appendChild (augury.toTree(), nullptr);
    if (auto xml = state.createXml())
        copyXmlToBinary (*xml, destData);
}

void Augur5Processor::setStateInformation (const void* data, int sizeInBytes)
{
    // A session (or a host's own preset) is a whole new sound: loaded between a fade out and a fade in.
    changeSound ([this, data, sizeInBytes] { restoreState (data, sizeInBytes); });
}

void Augur5Processor::restoreState (const void* data, int sizeInBytes)
{
    if (auto xml = getXmlFromBinary (data, sizeInBytes))
    {
        if (xml->hasTagName (parameters.state.getType()))
        {
            auto tree = juce::ValueTree::fromXml (*xml);
            // Sessions saved with 1.0 carry its own effects (chorus_*, phaser_*, echo_*, reverb_*): convert them.
            augur5::Settings legacy, saved;
            for (const auto& child : tree)
                if (child.hasProperty ("id"))
                {
                    const augur5::Settings::value_type setting { child["id"].toString(), static_cast<float> (child["value"]) };
                    (augur5::isLegacyEffectId (setting.first) ? legacy : saved).push_back (setting);
                }
            // Sessions saved before 1.3: the settings 1.3 added, with the values that keep their sound.
            const auto savedCount = saved.size();
            augur5::completeOlderSettings (saved);
            // Plugin state that is not a parameter: rack order and the AUGURY corners.
            fxOrderFromString (tree.getProperty ("fxOrder").toString());
            const auto scene = tree.getChildWithName ("AUGURY").createCopy();
            augury.fromTree (scene);
            for (auto old = tree.getChildWithName ("AUGURY"); old.isValid(); old = tree.getChildWithName ("AUGURY"))
                tree.removeChild (old, nullptr);
            uiScaleChosen = static_cast<bool> (tree.getProperty ("uiScaleChosen", false));
            parameters.replaceState (tree);
            // Sessions saved before 1.6 have no MORPH X / Y: the bird goes where their AUGURY scene had it.
            if (std::none_of (saved.begin(), saved.end(), [] (const auto& s) { return s.first == augur5::params::morph_x; })
                && scene.isValid())
                augury.placeBird ({ static_cast<float> (scene.getProperty ("x", 0.5)), static_cast<float> (scene.getProperty ("y", 0.5)) });
            // Sessions saved before 1.7 placed the POLY voices by voice: they keep it, so a project sounds as it did
            // (presets and new instances start CENTRED, D-060).
            if (std::none_of (saved.begin(), saved.end(), [] (const auto& s) { return s.first == augur5::params::spread_mode; }))
                saved.push_back ({ augur5::params::spread_mode, 1.0f });
            for (auto k = savedCount; k < saved.size(); ++k)
                if (auto* p = parameters.getParameter (saved[k].first))
                    p->setValueNotifyingHost (p->convertTo0to1 (saved[k].second));
            if (! legacy.empty())
            {
                augur5::convertLegacyEffects (legacy);
                for (const auto& [id, value] : legacy)
                    if (auto* p = parameters.getParameter (id))
                        p->setValueNotifyingHost (p->convertTo0to1 (value));
            }
            presets.setCurrentName (tree.getProperty ("presetName", "Init").toString());
            uiScale = static_cast<float> (tree.getProperty ("uiScale", 0.75));
            undoManager.clearUndoHistory();
            rememberStateOutsideParameters(); // the host's own state: nothing for it to save
            warmUpEngine();
        }
    }
}

void Augur5Processor::rememberStateOutsideParameters()
{
    const juce::ScopedLock sl (seenLock);
    seenAuguryRevision = augury.getRevision();
    seenFxOrder = fxOrderToString();
    seenPresetName = presets.getCurrentName();
}

void Augur5Processor::noticeStateOutsideParameters()
{
    const int revision = augury.getRevision();
    const auto order = fxOrderToString();
    const auto name = presets.getCurrentName();
    {
        const juce::ScopedLock sl (seenLock);
        if (revision == seenAuguryRevision && order == seenFxOrder && name == seenPresetName)
            return;
    }
    rememberStateOutsideParameters();
    updateHostDisplay (ChangeDetails().withNonParameterStateChanged (true));
}

void Augur5Processor::warmUpEngine()
{
    if (inSoundChange)
        return; // changeSound() warms the engine once the whole sound is in
    if (! prepared)
        return; // prepareToPlay will do it
    suspendProcessing (true);
    fillSnapshot();
    engine->setParams (snapshot);
    engine->warmUp();
    suspendProcessing (false);
}

juce::AudioProcessorEditor* Augur5Processor::createEditor()
{
    return new augur5::spatial::SpatialEditor (*this);
}

juce::AudioProcessor* JUCE_CALLTYPE createPluginFilter()
{
    return new Augur5Processor();
}
