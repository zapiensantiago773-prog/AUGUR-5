#include "Engine/SynthEngine.h"

#include "Util/FastMath.h"
#include "Util/Simd4.h"

#include <algorithm>
#include <cmath>

namespace augur
{

namespace
{
float dbToGain (float db) noexcept
{
    return db <= -59.9f ? 0.0f : std::pow (10.0f, db * 0.05f);
}

float panPositionFor (int index, int count) noexcept
{
    return count <= 1 ? 0.0f : -1.0f + 2.0f * static_cast<float> (index) / static_cast<float> (count - 1);
}
} // namespace

int SynthEngine::oversamplingFor (int quality, double hostSampleRate) noexcept
{
    const double target = quality <= 0 ? 0.0 : (quality == 1 ? 88200.0 : 176400.0);
    int factor = 1;
    while (factor < 4 && hostSampleRate * factor < target - 1.0)
        factor *= 2;
    return factor;
}

int SynthEngine::getLatencySamples() const noexcept
{
    // BLEP kernel latency (internal samples) + 127-tap decimator (2x) + 27-tap stage (4x).
    double latency = static_cast<double> (BlepRing::latency) / oversampling;
    if (oversampling >= 2)
        latency += HalfbandDecimator::centre / 2.0;
    if (oversampling == 4)
        latency += HalfbandKernel<27>::centre / 4.0;
    return static_cast<int> (std::lround (latency));
}

void SynthEngine::prepare (double hostSampleRate, std::uint64_t unitSeed, int oversamplingFactor)
{
    hostRate = hostSampleRate;
    oversampling = oversamplingFactor == 1 || oversamplingFactor == 2 || oversamplingFactor == 4 ? oversamplingFactor
                                                                                                 : oversamplingFor (1, hostSampleRate);
    internalRate = hostSampleRate * oversampling;
    const double controlRate = hostSampleRate / controlInterval;

    for (size_t i = 0; i < voices.size(); ++i)
    {
        voices[i].prepare (internalRate, controlRate, deriveSeed (unitSeed, 100 + i));
        voices[i].setTrimIndex (static_cast<int> (i % 8));
    }

    for (auto& f : spareFilters)
        f.prepare (internalRate);
    lfo.prepare (internalRate, deriveSeed (unitSeed, 7));
    floorNoise.setSeed (deriveSeed (unitSeed, 8));
    wheelModNoise.prepare (internalRate, deriveSeed (unitSeed, 10));
    fadeInPos = 1.0f;
    fadeInStep = static_cast<float> (1.0 / (0.006 * internalRate));
    rack.prepare (hostSampleRate, deriveSeed (unitSeed, 9));
    fuzz.prepare (internalRate);

    dcCoeff = static_cast<float> (1.0 - std::exp (-2.0 * 3.14159265358979 * 6.0 / hostSampleRate));
    voiceBass.prepare (hostSampleRate);
    panCoeff = 1.0 - std::exp (-1.0 / (0.02 * hostSampleRate));
    stackStep = 1.0 / (0.02 * hostSampleRate);
    fxCoeff = static_cast<float> (1.0 - std::exp (-(controlInterval / hostSampleRate) / 0.03));
    panGlide = static_cast<float> (1.0 - std::exp (-(controlInterval / hostSampleRate) / 0.03));
    sig.sampleRate = internalRate;

    paramsInitialised = false;
    reset();
}

void SynthEngine::reset() noexcept
{
    for (auto& v : voices)
        v.reset();
    inChunk.fill (false);
    for (auto& l : voiceLevels)
        l.store (0.0f, std::memory_order_relaxed);
    for (auto& n : voiceNotes)
        n.store (-1, std::memory_order_relaxed);

    keyDown.fill (false);
    sustained.fill (false);
    monoStackSize = 0;
    sustainDown = false;
    noteCounter = 0;
    nextVoice = 0;

    decimL.reset();
    decimR.reset();
    quadL.reset();
    quadR.reset();
    dcL = dcR = 0.0f;
    voiceBass.reset();
    outputStageFresh = true; // (the parameters here may still be the previous sound's)
    rack.reset();
    fuzz.reset();
    fuzzActive = false;

    sampleCounter = 0;
    chunkPos = 0;
    lfo2Phase = 0.0; // the free-running LFO 2 restarts too: after prepare / reset the instrument is in a known state

    arp.reset();
    arpSteps = 0;
    arpStepMeter.store (0, std::memory_order_relaxed);
    lfo2PhaseMeter.store (0.0f, std::memory_order_relaxed);
    freeOriginSample = 0;
    freeOriginBeat = 0.0;
    freeBpm = bpm;
}

void SynthEngine::setTransport (double newBpm, bool isPlaying, double ppqAtBlockStart) noexcept
{
    bpm = newBpm > 1.0 ? newBpm : 120.0;
    if (bpm != freeBpm)
        rebaseFreeClock();
    playing = isPlaying;
    ppqBlockStart = ppqAtBlockStart;
    samplesSinceBlockStart = 0;

    if (! arp.isRunning())
    {
        lastPlaying = playing;
        return;
    }
    // Transport started/stopped, looped or located: pick the arpeggio up on the new grid.
    const auto st = arpSettings();
    const double b = beatNow(), next = arp.nextStepBeat();
    const bool jumped = playing && (next < b - 0.5 * st.stepBeats || next > b + 2.5 * st.stepBeats);
    if (playing != lastPlaying || jumped)
    {
        if (arp.soundingNote() >= 0)
            releaseNote (arp.soundingNote());
        arp.start (b, playing, st);
    }
    lastPlaying = playing;
}

//==============================================================================
// Arpeggiator

Arpeggiator::Settings SynthEngine::arpSettings() const noexcept
{
    Arpeggiator::Settings st;
    st.mode = static_cast<Arpeggiator::Mode> (std::clamp (pending.arpMode, 0, 4));
    st.octaves = std::clamp (pending.arpOctaves, 1, 4);
    st.stepBeats = arpRateBeats[static_cast<size_t> (std::clamp (pending.arpRate, 0, 7))];
    st.gate = std::clamp (pending.arpGate, 0.02f, 1.0f);
    st.swing = std::clamp (pending.arpSwing, 0.0f, 0.5f);
    st.latch = pending.arpLatch;
    return st;
}

double SynthEngine::beatNow() const noexcept
{
    if (playing)
        return ppqBlockStart + static_cast<double> (samplesSinceBlockStart) * bpm / (60.0 * hostRate);
    return freeOriginBeat + static_cast<double> (sampleCounter - freeOriginSample) * freeBpm / (60.0 * hostRate);
}

void SynthEngine::rebaseFreeClock() noexcept
{
    freeOriginBeat += static_cast<double> (sampleCounter - freeOriginSample) * freeBpm / (60.0 * hostRate);
    freeOriginSample = sampleCounter;
    freeBpm = bpm;
}

void SynthEngine::stopArp() noexcept
{
    if (arp.soundingNote() >= 0)
        releaseNote (arp.soundingNote());
    arp.stop();
}

void SynthEngine::runArp() noexcept
{
    if (! arp.isRunning())
        return;
    const auto st = arpSettings();
    const double b = beatNow() + 1.0e-9;
    Arpeggiator::Event events[3];
    for (int guard = 0; guard < 4; ++guard)
    {
        const int n = arp.fire (b, st, events);
        if (n == 0)
            break;
        for (int e = 0; e < n; ++e)
        {
            if (events[e].on)
            {
                triggerNote (events[e].note, events[e].velocity);
                ++arpSteps;
                arpStepMeter.store ((static_cast<std::uint64_t> (arpSteps) << 8) | 0x80u | static_cast<std::uint64_t> (events[e].note & 127),
                                    std::memory_order_relaxed);
            }
            else
                releaseNote (events[e].note);
        }
    }
}

int SynthEngine::samplesToArpEvent() const noexcept
{
    if (! arp.isRunning())
        return 1 << 30;
    const double tempo = playing ? bpm : freeBpm;
    const double samples = (arp.nextEventBeat() - beatNow()) * 60.0 * hostRate / tempo;
    if (samples > 1.0e9)
        return 1 << 30;
    return std::max (1, static_cast<int> (std::ceil (samples - 1.0e-6)));
}

//==============================================================================
// Voice allocation

int SynthEngine::activeVoiceCount() const noexcept
{
    return std::clamp (pending.voiceCount, 1, maxVoices);
}

void SynthEngine::noteOn (int note, float velocity) noexcept
{
    syncMode();
    note = std::clamp (note, 0, 127);
    const auto n = static_cast<size_t> (note);
    keyDown[n] = true;
    sustained[n] = false;

    if (pending.arpOn)
    {
        const auto st = arpSettings();
        if (arp.keyDown (note, velocity, st))
        {
            arp.start (beatNow(), playing, st);
            lastPlaying = playing;
            runArp(); // a free-running arpeggio starts on this very sample
        }
        return;
    }
    triggerNote (note, velocity);
}

void SynthEngine::triggerNote (int note, float velocity) noexcept
{
    keyVelocity[static_cast<size_t> (note)] = velocity;

    if (isMonoMode())
    {
        int w = 0;
        for (int i = 0; i < monoStackSize; ++i)
            if (monoStack[static_cast<size_t> (i)] != note)
                monoStack[static_cast<size_t> (w++)] = monoStack[static_cast<size_t> (i)];
        monoStackSize = w;
        const bool wasHolding = monoStackSize > 0;
        if (monoStackSize < static_cast<int> (monoStack.size()))
            monoStack[static_cast<size_t> (monoStackSize++)] = note;
        monoTrigger (note, velocity, ! (pending.legato && wasHolding));
        return;
    }

    const int count = activeVoiceCount();
    const int stack = pending.voiceMode == 1 && count >= 2 ? 2 : 1; // DUO: two voices per note
    int taken = -1;

    for (int layer = 0; layer < stack; ++layer)
    {
        int chosen = -1;

        // 1. A voice that last played this note (keeps a key's "personality", avoids double voices).
        for (int i = 0; i < count && chosen < 0; ++i)
            if (i != taken && voices[static_cast<size_t> (i)].getNote() == note && voices[static_cast<size_t> (i)].isActive())
                chosen = i;

        // 2. Rotate through free voices (shows the per-voice analog variation, like the original assigner).
        for (int k = 0; k < count && chosen < 0; ++k)
        {
            const int i = (nextVoice + k) % count;
            if (i != taken && ! voices[static_cast<size_t> (i)].isActive())
                chosen = i;
        }

        // 3. Oldest releasing voice, 4. oldest held voice.
        for (int pass = 0; pass < 2 && chosen < 0; ++pass)
        {
            std::uint64_t oldest = UINT64_MAX;
            for (int i = 0; i < count; ++i)
            {
                const auto& v = voices[static_cast<size_t> (i)];
                if (i != taken && (pass == 0 ? v.isReleasing() : true) && v.getOrder() < oldest)
                {
                    oldest = v.getOrder();
                    chosen = i;
                }
            }
        }

        SynthVoice::NoteOn on;
        on.note = note;
        on.velocity = velocity;
        on.retrigger = true;
        on.glide = pending.glide > 0.0005f;
        if (stack == 2)
        {
            // DUO: the two layers detune in opposite directions (up to +-25 cents) and open in stereo.
            const float side = layer == 0 ? -1.0f : 1.0f;
            on.unisonOffset = side * pending.voiceDetune * 0.25f;
            on.panPosition = side;
        }
        else
        {
            on.panPosition = panPositionFor (chosen, count);
            if (spreadCentred (pending))
            {
                const auto& v = voices[static_cast<size_t> (chosen)];
                on.panShift = panCentreFor (pending, &v, v.panPlaceAt (pending, on.panPosition), v.panWeightAt (pending, velocity));
            }
        }
        on.order = ++noteCounter;
        on.lfo2Phase = lfo2PhaseNow();
        startVoice (voices[static_cast<size_t> (chosen)], on);
        nextVoice = (chosen + 1) % count;
        taken = chosen;
    }
}

float SynthEngine::panCentreFor (const SynthParams& p, const SynthVoice* skip, float extraPlace, float extraWeight) const noexcept
{
    // Constant-power law: a voice at pan x puts cos^2 / sin^2 of (x + 1) * pi/4 of its energy left / right, so
    // left - right = -sin (x * pi/2). The voices sit at PAN + place + d; the shift d makes the image's balance that of
    // one source at PAN: f (d) = sum w sin ((P + q + d) pi/2) - sum w sin (P pi/2) = 0. With S = sum w sin (q pi/2),
    // C = sum w cos (q pi/2): sum w sin (q pi/2 + phi) = R sin (phi + atan2 (S, C)), which gives d exactly (at PAN 0,
    // d = -(2/pi) atan2 (S, C)) while no voice is pushed past a side. A voice pushed past one (wide SPREAD, a lone note
    // against a cluster) stops there, as its own pan does; f stays monotonic in d, so a safeguarded Newton search
    // finishes the job (usually no step at all).
    constexpr double halfPi = 1.57079632679489662;
    std::array<double, maxVoices + 1> w {}, q {};
    int n = 0;
    double s = 0.0, c = 0.0, total = 0.0;
    const auto add = [&] (double weight, double place) {
        w[static_cast<size_t> (n)] = weight;
        q[static_cast<size_t> (n++)] = place;
        s += weight * std::sin (place * halfPi);
        c += weight * std::cos (place * halfPi);
        total += weight;
    };
    if (extraWeight > 0.0f)
        add (extraWeight, extraPlace);
    for (const auto& v : voices)
        if (&v != skip && v.isActive())
            add (v.panWeight (p), v.panPlace (p));
    if (total < 1.0e-12)
        return 0.0f; // nothing sounding: nothing to centre

    // The voice clamps PAN + place + shift to -1..1.
    const double pan = std::clamp (static_cast<double> (p.voicePan), -1.0, 1.0);
    const double target = total * std::sin (pan * halfPi);
    const double r = std::sqrt (s * s + c * c);
    const double phi = (r > 1.0e-12 ? std::asin (std::clamp (target / r, -1.0, 1.0)) : 0.0) - std::atan2 (s, c);
    double d = phi / halfPi - pan, lo = -3.0, hi = 3.0;
    for (int it = 0; it < 12; ++it)
    {
        double f = -target, slope = 0.0;
        for (int k = 0; k < n; ++k)
        {
            const double x = pan + q[static_cast<size_t> (k)] + d;
            const double xc = std::clamp (x, -1.0, 1.0);
            f += w[static_cast<size_t> (k)] * std::sin (xc * halfPi);
            if (x > -1.0 && x < 1.0)
                slope += w[static_cast<size_t> (k)] * std::cos (xc * halfPi) * halfPi;
        }
        if (std::abs (f) <= 1.0e-6 * total)
            break;
        (f > 0.0 ? hi : lo) = d;
        const double next = slope > 1.0e-9 ? d - f / slope : 0.5 * (lo + hi);
        d = next > lo && next < hi ? next : 0.5 * (lo + hi);
    }
    return static_cast<float> (d);
}

void SynthEngine::startVoice (SynthVoice& voice, const SynthVoice::NoteOn& on) noexcept
{
    inChunk[static_cast<size_t> (&voice - voices.data())] = true;
    if (! voice.isActive())
        for (const auto& other : voices)
            if (&other != &voice && other.isActive())
            {
                voice.copyCouplingFrom (other);
                break;
            }
    voice.noteOn (on);
}

double SynthEngine::lfo2PhaseNow() const noexcept
{
    // Position inside the current control chunk: identical however the host splits its blocks.
    return sig.lfo2PhaseStart + static_cast<double> (chunkPos * oversampling) * sig.lfo2Inc;
}

void SynthEngine::warmUp() noexcept
{
    // A new sound (preset, session, prepare) starts at its own settings: no 20 ms glide of level, cutoff,
    // mixer... from the previous sound's values into the first notes.
    paramsInitialised = false;
    controlUpdate(); // current parameters into the chunk signals
    constexpr double seconds = 0.06; // per measurement phase (see SynthVoice::warmUp)
    const int chunks = static_cast<int> (seconds * hostRate / controlInterval) + 1;
    // Voice 0 settles for everyone (its filter and coupling capacitors charged for the new sound); when it is
    // playing a held note, a copy of it does, so that note keeps sounding through a preset change.
    SynthVoice* warm = &voices[0];
    if (voices[0].isActive())
    {
        warmVoice = voices[0];
        warm = &warmVoice;
    }
    warm->warmUp (sig, chunks);
    for (auto& v : voices)
        if (&v != warm)
            v.copyCouplingFrom (*warm);
    chunkPos = 0; // the next process() starts a fresh control chunk
}

void SynthEngine::clearTails() noexcept
{
    // Called in silence, between a sound and the next: whatever is still stored downstream of the voices (the
    // effects' tails, the decimators' history, the output DC blocker) belongs to the old sound and would sound at
    // full level as the new one fades in.
    rack.reset();
    fuzz.reset();
    decimL.reset();
    decimR.reset();
    quadL.reset();
    quadR.reset();
    dcL = dcR = 0.0f;
    voiceBass.reset();
    outputStageFresh = true;
    // Voices whose key is up, their release still ringing: the fade has silenced them already. They rest, so the new
    // sound's next note starts from silence and not from the old tail (a slow attack would otherwise start halfway
    // up, several dB too loud: a rack or preset loaded on a track that has just played, D-071). Notes still held,
    // by a key or the pedal, keep sounding through the change.
    bool anySounding = false;
    for (auto& v : voices)
    {
        if (v.isActive() && ! v.isHeld())
            v.reset();
        anySounding = anySounding || v.isActive();
    }
    // Nothing held: the new sound's first notes take the voices a freshly opened instance would (each voice has its
    // own analog variation), so a rack or preset loaded on a track that has played sounds as the reopened project.
    if (! anySounding)
        nextVoice = 0;
}

void SynthEngine::monoTrigger (int note, float velocity, bool retrigger) noexcept
{
    const int count = pending.unison ? activeVoiceCount() : 1;
    for (int i = 0; i < count; ++i)
    {
        SynthVoice::NoteOn on;
        on.note = note;
        on.velocity = velocity;
        on.retrigger = retrigger;
        on.glide = pending.glide > 0.0005f;
        // Unison: symmetric detune, up to +-25 cents at VOICE DETUNE = 1, spread across the stereo field.
        on.unisonOffset = count > 1 ? panPositionFor (i, count) * pending.voiceDetune * 0.25f : 0.0f;
        on.panPosition = panPositionFor (i, count);
        on.order = ++noteCounter;
        on.lfo2Phase = lfo2PhaseNow();
        startVoice (voices[static_cast<size_t> (i)], on);
    }
}

void SynthEngine::releaseNote (int note) noexcept
{
    if (isMonoMode())
    {
        int w = 0;
        for (int i = 0; i < monoStackSize; ++i)
            if (monoStack[static_cast<size_t> (i)] != note)
                monoStack[static_cast<size_t> (w++)] = monoStack[static_cast<size_t> (i)];
        const bool wasTop = monoStackSize > 0 && monoStack[static_cast<size_t> (monoStackSize - 1)] == note;
        monoStackSize = w;

        if (monoStackSize > 0)
        {
            if (wasTop)
            {
                const int top = monoStack[static_cast<size_t> (monoStackSize - 1)];
                monoTrigger (top, keyVelocity[static_cast<size_t> (top)], ! pending.legato);
            }
        }
        else
        {
            for (auto& v : voices)
                if (v.isHeld())
                    v.noteOff();
        }
        return;
    }

    for (auto& v : voices)
        if (v.isHeld() && v.getNote() == note)
            v.noteOff();
}

void SynthEngine::noteOff (int note) noexcept
{
    syncMode();
    note = std::clamp (note, 0, 127);
    keyDown[static_cast<size_t> (note)] = false;
    if (sustainDown)
    {
        sustained[static_cast<size_t> (note)] = true;
        return;
    }
    keyReleased (note);
}

void SynthEngine::keyReleased (int note) noexcept
{
    if (! pending.arpOn)
    {
        releaseNote (note);
        return;
    }
    if (arp.keyUp (note, arpSettings()))
        stopArp();
}

void SynthEngine::setSustain (bool down) noexcept
{
    sustainDown = down;
    if (down)
        return;
    for (int n = 0; n < 128; ++n)
    {
        if (sustained[static_cast<size_t> (n)])
        {
            sustained[static_cast<size_t> (n)] = false;
            if (! keyDown[static_cast<size_t> (n)])
                keyReleased (n);
        }
    }
}

void SynthEngine::setPolyPressure (int note, float v) noexcept
{
    for (auto& voice : voices)
        if (voice.isActive() && voice.getNote() == note)
            voice.setPressure (v);
}

void SynthEngine::allNotesOff() noexcept
{
    for (auto& v : voices)
        if (v.isActive())
            v.noteOff();
    keyDown.fill (false);
    sustained.fill (false);
    monoStackSize = 0;
    arp.reset();
}

void SynthEngine::allSoundOff() noexcept
{
    allNotesOff();
    for (auto& v : voices)
        v.reset();
    inChunk.fill (false);
}

void SynthEngine::syncMode() noexcept
{
    const bool mono = isMonoMode();
    const int count = activeVoiceCount();
    if (mono != lastMonoMode || pending.voiceMode != lastVoiceMode)
    {
        // Poly <-> mono/unison: the assignment scheme changes, start clean.
        for (auto& v : voices)
            if (v.isActive())
                v.noteOff();
        monoStackSize = 0;
    }
    else if (! mono && count < lastVoiceCount)
    {
        // Fewer voices: only the ones that no longer exist are released.
        for (int v = count; v < maxVoices; ++v)
            if (voices[static_cast<size_t> (v)].isActive())
                voices[static_cast<size_t> (v)].noteOff();
        nextVoice %= count;
    }
    lastMonoMode = mono;
    lastVoiceCount = count;
    lastVoiceMode = pending.voiceMode;

    if (pending.arpOn != lastArpOn)
    {
        // Arpeggiator switched: held notes belong to the other mode, start clean.
        for (auto& v : voices)
            if (v.isActive())
                v.noteOff();
        arp.reset();
        monoStackSize = 0;
        keyDown.fill (false);
        sustained.fill (false);
    }
    else if (pending.arpOn && lastArpLatch && ! pending.arpLatch && arp.unlatch())
        stopArp();
    lastArpOn = pending.arpOn;
    lastArpLatch = pending.arpLatch;
}

//==============================================================================
// Rendering

void SynthEngine::process (float* left, float* right, int numSamples) noexcept
{
    int done = 0;
    while (done < numSamples)
    {
        if (chunkPos == 0)
            controlUpdate();
        runArp();

        const int len = std::min ({ numSamples - done, controlInterval - chunkPos, samplesToArpEvent() });
        renderSegment (left + done, right + done, chunkPos, len);

        chunkPos += len;
        if (chunkPos == controlInterval)
            chunkPos = 0;
        done += len;
        sampleCounter += len;
        samplesSinceBlockStart += len;
    }
}

void SynthEngine::controlUpdate() noexcept
{
    params = pending;
    const int n = controlInterval * oversampling;
    sig.numSamples = n;
    sig.params = &params;

    const auto initSmoother = [&] (LinearSmoother& s, double seconds, float value, double rate) {
        s.reset (rate, seconds, value);
    };

    const float cutoffOct = std::log2 (std::clamp (params.cutoffHz, 10.0f, 25000.0f));
    const float level = dbToGain (params.levelDb) * dbToGain (params.masterVolumeDb);
    const auto onOff = [] (bool b) { return b ? 1.0f : 0.0f; };

    if (! paramsInitialised)
    {
        initSmoother (smOsc1Pw, 0.02, params.osc1Pw, internalRate);
        initSmoother (smOsc2Pw, 0.02, params.osc2Pw, internalRate);
        initSmoother (smSaw1, 0.005, onOff (params.osc1Saw), internalRate);
        initSmoother (smPulse1, 0.005, onOff (params.osc1Pulse), internalRate);
        initSmoother (smSaw2, 0.005, onOff (params.osc2Saw), internalRate);
        initSmoother (smTri2, 0.005, onOff (params.osc2Tri), internalRate);
        initSmoother (smPulse2, 0.005, onOff (params.osc2Pulse), internalRate);
        initSmoother (smMix1, 0.02, params.mixOsc1, internalRate);
        initSmoother (smMix2, 0.02, params.mixOsc2, internalRate);
        initSmoother (smMixNoise, 0.02, params.mixNoise, internalRate);
        initSmoother (smDrive, 0.02, params.mixDrive, internalRate);
        initSmoother (smCutoff, 0.01, cutoffOct, internalRate);
        initSmoother (smReso, 0.02, params.resonance, internalRate);
        initSmoother (smEnvAmt, 0.02, params.envAmount, internalRate);
        initSmoother (smPmFenv, 0.02, params.pmFilterEnv, internalRate);
        initSmoother (smPmOsc2, 0.02, params.pmOsc2, internalRate);
        initSmoother (smLfoAmount, 0.02, params.lfoAmount, internalRate);
        initSmoother (smWmMix, 0.02, params.wmMix, internalRate);
        initSmoother (smWmDepth, 0.01, std::clamp (params.wmAmount + modWheel, 0.0f, 1.0f), internalRate);
        initSmoother (smLevel, 0.02, level, hostRate);
        initSmoother (smMixRing, 0.02, params.mixRing, internalRate);
        initSmoother (smMixSub, 0.02, params.mixSub, internalRate);
        initSmoother (smCrossMod, 0.02, params.crossMod, internalRate);
        lastMonoMode = isMonoMode();
        lastVoiceCount = activeVoiceCount();
        lastVoiceMode = pending.voiceMode;
        lastArpOn = pending.arpOn;
        lastArpLatch = pending.arpLatch;
        panNow = params.voicePan;
        spreadNow = params.voiceSpread;
        hpfOctNow = std::log2 (std::max (1.0f, params.hpfHz));
        heldFilter = { params.filterModel, params.filterSlope, params.filterMode };
        duckState = 0;
        duckFrom = duckTo = 1.0f;
        paramsInitialised = true;
    }

    // Controls the voices read once per chunk glide here, chunk by chunk (30 ms): PAN, SPREAD and the HPF stepped
    // every 32 samples when they were moved or automated (second difference 9 .. 29 times the signal's own). At rest
    // the values are the parameters themselves, bit for bit.
    {
        const auto glide = [this] (float& now, float target, float snap) {
            now = std::abs (target - now) < snap ? target : now + (target - now) * panGlide;
            return now == target;
        };
        glide (panNow, params.voicePan, 1.0e-5f);
        params.voicePan = panNow;
        glide (spreadNow, params.voiceSpread, 1.0e-5f);
        params.voiceSpread = spreadNow;
        if (! glide (hpfOctNow, std::log2 (std::max (1.0f, params.hpfHz)), 1.0e-4f))
            params.hpfHz = std::exp2 (hpfOctNow);
    }

    // The filter's switches (MODEL, 24 / 12 dB, LP / BP / HP) change the circuit under a sounding note: a step in
    // its output (up to 326 times the signal's second difference). The voice bus dips to silence over 3 ms, the
    // circuit changes there, and the bus comes back over 5 ms. Nothing sounding: the switch is immediate.
    {
        const std::array<int, 3> wanted { params.filterModel, params.filterSlope, params.filterMode };
        bool sounding = false;
        for (const auto& v : voices)
            sounding = sounding || v.isActive();
        duckFrom = duckTo;
        if (duckState == 0 && wanted != heldFilter)
        {
            if (sounding)
                duckState = 1;
            else
                heldFilter = wanted;
        }
        if (duckState == 1)
        {
            duckTo = std::max (0.0f, duckTo - 1.0f / static_cast<float> (std::max (1, static_cast<int> (std::ceil (0.003 * hostRate / controlInterval)))));
            if (duckTo <= 0.0f)
                duckState = 2;
        }
        else if (duckState == 2)
        {
            if (duckFrom <= 0.0f)
                heldFilter = wanted; // at the bottom: the new circuit starts unheard
            duckTo = std::min (1.0f, duckTo + 1.0f / static_cast<float> (std::max (1, static_cast<int> (std::ceil (0.005 * hostRate / controlInterval)))));
            if (duckTo >= 1.0f)
                duckState = 0;
        }
        params.filterModel = heldFilter[0];
        params.filterSlope = heldFilter[1];
        params.filterMode = heldFilter[2];
    }

    syncMode();

    const auto fill = [n] (LinearSmoother& s, float target, ChunkSignals::Buffer& buf) {
        s.setTarget (target);
        for (size_t i = 0; i < static_cast<size_t> (n); ++i)
            buf[i] = s.next();
    };

    fill (smOsc1Pw, params.osc1Pw, sig.osc1Pw);
    fill (smOsc2Pw, params.osc2Pw, sig.osc2Pw);
    fill (smSaw1, onOff (params.osc1Saw), sig.saw1);
    fill (smPulse1, onOff (params.osc1Pulse), sig.pulse1);
    fill (smSaw2, onOff (params.osc2Saw), sig.saw2);
    fill (smTri2, onOff (params.osc2Tri), sig.tri2);
    fill (smPulse2, onOff (params.osc2Pulse), sig.pulse2);
    fill (smMix1, params.mixOsc1, sig.mix1);
    fill (smMix2, params.mixOsc2, sig.mix2);
    fill (smMixNoise, params.mixNoise, sig.mixNoise);
    fill (smDrive, params.mixDrive, sig.drive);
    fill (smCutoff, cutoffOct, sig.cutoffOct);
    fill (smReso, params.resonance, sig.resonance);
    fill (smEnvAmt, params.envAmount, sig.envAmount);
    fill (smPmFenv, params.pmFilterEnv, sig.pmFilterEnv);
    fill (smPmOsc2, params.pmOsc2, sig.pmOsc2);
    fill (smMixRing, params.mixRing, sig.mixRing);
    fill (smMixSub, params.mixSub, sig.mixSub);
    fill (smCrossMod, params.crossMod, sig.crossMod);

    // LFO 2 clock: free-running phase shared by all voices (Hz, or locked to the song when synced).
    {
        double rate2 = std::clamp (static_cast<double> (params.lfo2Rate), 0.01, 50.0);
        if (params.lfo2Sync)
        {
            const double beats = lfoDivisionBeats[static_cast<size_t> (std::clamp (params.lfo2Division, 0, static_cast<int> (lfoDivisionBeats.size()) - 1))];
            rate2 = bpm / 60.0 / beats;
            if (playing)
            {
                const double ppqNow = ppqBlockStart + static_cast<double> (samplesSinceBlockStart) * bpm / (60.0 * hostRate);
                lfo2Phase = ppqNow / beats;
            }
        }
        lfo2Phase -= std::floor (lfo2Phase);
        sig.lfo2Inc = rate2 / internalRate;
        sig.lfo2PhaseStart = lfo2Phase;
        lfo2Phase += sig.lfo2Inc * n;
        lfo2PhaseMeter.store (static_cast<float> (lfo2Phase - std::floor (lfo2Phase)), std::memory_order_relaxed);
    }
    smLevel.setTarget (level);

    sig.modWheel = modWheel;
    sig.channelPressure = channelPressure;
    sig.bendSemitones = bend * static_cast<float> (bend >= 0.0f ? params.pitchBendRange : params.pitchBendDown);
    sig.tuneSemitones = params.masterTuneCents * 0.01f;

    // Shared LFO (free-running, or locked to the host's beat position when synced and playing).
    double rate = std::clamp (static_cast<double> (params.lfoRate), 0.01, 50.0);
    if (params.lfoSync)
    {
        const double beats = lfoDivisionBeats[static_cast<size_t> (std::clamp (params.lfoDivision, 0, static_cast<int> (lfoDivisionBeats.size()) - 1))];
        rate = bpm / 60.0 / beats;
        if (playing)
        {
            const double ppqNow = ppqBlockStart + static_cast<double> (samplesSinceBlockStart) * bpm / (60.0 * hostRate);
            lfo.setPhase (ppqNow / beats);
        }
    }
    for (const auto& s : params.matrix)
    {
        if (s.dest != ModDest::LfoRate || s.amount == 0.0f || ! isMatrixRouteActive (s.source, s.dest))
            continue;
        const float src = s.source == ModSource::ModWheel ? modWheel : channelPressure;
        rate *= static_cast<double> (fastmath::exp2 (s.amount * src * 3.0f));
    }
    // A hint of analog instability on the LFO rate.
    rate *= 1.0 + 0.004 * params.analogAge * static_cast<double> (floorNoise.nextBipolar());

    // The matrix gets the LFO centred and scaled by LFO AMOUNT. WHEEL-MOD (common to all voices, as on the Prophet's
    // master summers) gets the LFO with the Prophet's polarities mixed with pink noise by SOURCE MIX, at a depth of
    // INITIAL + MOD wheel; the voices switch it to FREQ A / FREQ B / PW A / PW B / FILTER.
    const int waveSetting = std::clamp (params.lfoWave, 0, Lfo::numWaveSettings - 1);
    smLfoAmount.setTarget (params.lfoAmount);
    smWmMix.setTarget (params.wmMix);
    smWmDepth.setTarget (std::clamp (params.wmAmount + modWheel, 0.0f, 1.0f));
    for (size_t i = 0; i < static_cast<size_t> (n); ++i)
    {
        const auto shapes = lfo.processShapes (rate, waveSetting);
        sig.lfo[i] = shapes.centred * smLfoAmount.next();
        const float mix = smWmMix.next();
        const float source = shapes.prophet * (1.0f - mix) + wheelModNoise.next() * mix;
        const float depth = smWmDepth.next();
        sig.wmodLin[i] = source * depth;
        sig.wmodSq[i] = source * depth * depth;
    }

    // SPREAD CENTRED: where the POLY voices' common shift should be now (0 otherwise: the voices glide back).
    sig.panCentre = spreadCentred (params) ? panCentreFor (params, nullptr, 0.0f, 0.0f) : 0.0f;
    sig.panGlide = panGlide;

    for (size_t v = 0; v < voices.size(); ++v)
    {
        voices[v].updateControl (sig);
        inChunk[v] = voices[v].isActive();
    }

    // Effect send levels fade in/out instead of switching.
}

void SynthEngine::renderSegment (float* left, float* right, int offset, int numSamples) noexcept
{
    const int iStart = offset * oversampling;
    const int iCount = numSamples * oversampling;
    std::fill_n (busL.begin(), iCount, 0.0f);
    std::fill_n (busR.begin(), iCount, 0.0f);

    // Active voices are processed in groups of four: each voice runs its front half (oscillators, CV path,
    // modulation, mixer) over the whole segment into the group's lane buffers, then the group runs the back half
    // (drive, filter, coupling capacitor, VCA, pan) with one voice per SIMD lane. Filter state and coupling charge
    // are loaded per segment and written back, so the scalar voice objects stay the reference state.
    std::array<SynthVoice*, maxVoices> active {};
    int numActive = 0;
    for (size_t v = 0; v < voices.size(); ++v)
        if (voices[v].isActive() || inChunk[v])
        {
            voices[v].beginRender (sig);
            active[static_cast<size_t> (numActive++)] = &voices[v];
        }

    using namespace simd;
    const float outScale = SynthVoice::outputScale();
    for (int g0 = 0; g0 < numActive; g0 += 4)
    {
        const int lanes = std::min (4, numActive - g0);
        std::array<SynthVoice*, 4> group {};
        std::array<LadderFilter*, 4> filters {};
        float charge[4] = { 0.0f, 0.0f, 0.0f, 0.0f };
        for (int k = 0; k < 4; ++k)
        {
            if (k < lanes)
            {
                group[static_cast<size_t> (k)] = active[static_cast<size_t> (g0 + k)];
                filters[static_cast<size_t> (k)] = &group[static_cast<size_t> (k)]->getFilter();
                charge[k] = group[static_cast<size_t> (k)]->couplingCharge();
            }
            else
            {
                filters[static_cast<size_t> (k)] = &spareFilters[static_cast<size_t> (k)];
            }
        }

        LadderFilter::Lanes state;
        LadderFilter::gather (state, filters.data());
        F4 dc = load (charge);
        const F4 coeff = splat (group[0]->couplingCoeff());

        const SynthVoice::FrontLanes lanesOut { front.bus.data(), front.cutoffOct.data(), front.resonance.data(),
                                                front.gain.data(), front.panL.data(), front.panR.data() };
        for (int k = 0; k < lanes; ++k)
            group[static_cast<size_t> (k)]->renderFront (sig, static_cast<size_t> (iStart), iCount, lanesOut, k);
        for (int k = lanes; k < 4; ++k) // idle lanes: silence
            for (int j = 0; j < iCount; ++j)
            {
                const auto o = static_cast<size_t> (j) * 4 + static_cast<size_t> (k);
                front.bus[o] = front.cutoffOct[o] = front.resonance[o] = front.gain[o] = front.panL[o] = front.panR[o] = 0.0f;
            }

        for (int j = 0; j < iCount; ++j)
        {
            const auto i = static_cast<size_t> (iStart + j);
            const auto o = static_cast<size_t> (j) * 4;
            const F4 bus = load (front.bus.data() + o);
            const F4 pre = bus * splat (0.9f + 3.0f * sig.drive[i]);
            const F4 x = simd::tanh (pre * splat (0.5f)) * splat (2.0f);
            const F4 fc = simd::exp2 (min (load (front.cutoffOct.data() + o), splat (15.0f)));
            const F4 yRaw = filters[0]->process4 (state, x, fc, load (front.resonance.data() + o));
            const F4 y = yRaw - dc;
            dc = dc + y * coeff;
            const F4 out = simd::tanh (y * load (front.gain.data() + o) * splat (0.6f)) * splat (outScale / 0.6f);

            alignas (16) float l[4], r[4];
            store (l, out * load (front.panL.data() + o));
            store (r, out * load (front.panR.data() + o));
            const auto jj = static_cast<size_t> (j);
            for (int k = 0; k < lanes; ++k)
            {
                busL[jj] += l[k];
                busR[jj] += r[k];
            }
        }

        LadderFilter::scatter (state, filters.data(), lanes);
        store (charge, dc);
        for (int k = 0; k < lanes; ++k)
            group[static_cast<size_t> (k)]->couplingCharge() = charge[k];
    }
    for (size_t v = 0; v < voices.size(); ++v)
    {
        const bool sounding = voices[v].isActive();
        voiceLevels[v].store (sounding ? voices[v].getLevel() : 0.0f, std::memory_order_relaxed);
        voiceNotes[v].store (sounding ? voices[v].getNote() : -1, std::memory_order_relaxed);
    }

    // A new sound comes in under a short fade on the bus, before FUZZ, the decimators and the effects: their delay
    // lines fill with the fade too, so the first echoes of the new sound come in as smoothly as the sound itself.
    if (duckFrom < 1.0f || duckTo < 1.0f) // a filter switch in progress (see controlUpdate)
    {
        const float inv = 1.0f / static_cast<float> (controlInterval * oversampling);
        for (int i = 0; i < iCount; ++i)
        {
            const float g = duckFrom + (duckTo - duckFrom) * static_cast<float> (iStart + i + 1) * inv;
            busL[static_cast<size_t> (i)] *= g;
            busR[static_cast<size_t> (i)] *= g;
        }
    }
    if (fadeInPos < 1.0f)
    {
        for (int i = 0; i < iCount; ++i)
        {
            fadeInPos = std::min (1.0f, fadeInPos + fadeInStep);
            const float g = 0.5f - 0.5f * std::cos (3.14159265f * fadeInPos);
            busL[static_cast<size_t> (i)] *= g;
            busR[static_cast<size_t> (i)] *= g;
        }
    }

    // FUZZ pedal on the oversampled bus, before the decimator (it oversamples further inside).
    if (params.fuzzOn || fuzzActive)
    {
        fuzzActive = true;
        fuzz.process (busL.data(), busR.data(), iCount, params.fuzzOn, params.fuzzSustain, params.fuzzTone, params.fuzzVolume,
                      params.fuzzMix);
        if (! params.fuzzOn && fuzz.isIdle())
        {
            fuzzActive = false;
            fuzz.reset();
        }
    }

    const float floorAmp = 1.6e-5f * params.analogAge;
    const double panTarget = (std::clamp (params.voicePan, -1.0f, 1.0f) + 1.0) * 0.25 * 3.14159265358979;
    const double stackTarget = params.unison || params.voiceMode == 1 ? 1.0 : 0.0; // UNISON or DUO
    if (outputStageFresh)
    {
        outputStageFresh = false;
        panAngle = panTarget;
        panAxisL = std::cos (panAngle);
        panAxisR = std::sin (panAngle);
        stackBlend = stackTarget;
    }
    for (int k = 0; k < numSamples; ++k)
    {
        const auto kk = static_cast<size_t> (k);
        float l, r;
        if (oversampling == 4)
        {
            const float l0 = quadL.process (busL[4 * kk], busL[4 * kk + 1]), l1 = quadL.process (busL[4 * kk + 2], busL[4 * kk + 3]);
            const float r0 = quadR.process (busR[4 * kk], busR[4 * kk + 1]), r1 = quadR.process (busR[4 * kk + 2], busR[4 * kk + 3]);
            l = decimL.process (l0, l1);
            r = decimR.process (r0, r1);
        }
        else if (oversampling == 2)
        {
            l = decimL.process (busL[2 * kk], busL[2 * kk + 1]);
            r = decimR.process (busR[2 * kk], busR[2 * kk + 1]);
        }
        else
        {
            l = busL[kk];
            r = busR[kk];
        }
        // DC blocker (AC-coupled output) + a whisper of analog noise floor.
        dcL += (l - dcL) * dcCoeff;
        dcR += (r - dcR) * dcCoeff;
        double ol = l - dcL + floorAmp * floorNoise.nextBipolar();
        double orr = r - dcR + floorAmp * floorNoise.nextBipolar();
        if (panAngle != panTarget)
        {
            panAngle = std::abs (panTarget - panAngle) < 1.0e-6 ? panTarget : panAngle + panCoeff * (panTarget - panAngle);
            panAxisL = std::cos (panAngle);
            panAxisR = std::sin (panAngle);
        }
        double ml = ol, mr = orr;
        voiceBass.process (ml, mr, panAxisL, panAxisR); // always running: no state to catch up when it fades in
        if (stackBlend != stackTarget)
            stackBlend = stackTarget > stackBlend ? std::min (stackTarget, stackBlend + stackStep) : std::max (stackTarget, stackBlend - stackStep);
        if (stackBlend > 0.0)
        {
            ol += stackBlend * (ml - ol);
            orr += stackBlend * (mr - orr);
        }
        left[k] = static_cast<float> (ol);
        right[k] = static_cast<float> (orr);
    }

    // Effects rack (any order), one stereo sample at a time; each unit costs nothing while switched off.
    for (int k = 0; k < numSamples; ++k)
    {
        double l = left[k], r = right[k];
        rack.process (l, r, params.fx, bpm);
        left[k] = static_cast<float> (l);
        right[k] = static_cast<float> (r);
    }
    compGr.store (rack.compGainReduction(), std::memory_order_relaxed);
    phaserHzMeter.store (static_cast<float> (rack.phaserHz()), std::memory_order_relaxed);
    flangerMsMeter.store (static_cast<float> (rack.flangerMs()), std::memory_order_relaxed);
    echoHeadMeter.store (static_cast<float> (rack.echoHeadMs (0)), std::memory_order_relaxed);
    tempoMeter.store (bpm, std::memory_order_relaxed);

    for (int k = 0; k < numSamples; ++k)
    {
        const float g = smLevel.next();
        left[k] *= g;
        right[k] *= g;
    }
}

} // namespace augur
