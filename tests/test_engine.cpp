#include "TestHelpers.h"
#include "Engine/SynthEngine.h"
#include "Util/Random.h"

#include <catch2/catch_test_macros.hpp>
#include <catch2/generators/catch_generators.hpp>
#include <catch2/generators/catch_generators_range.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include <memory>

using augur::SynthEngine;
using augur::SynthParams;

namespace
{
struct Render
{
    std::vector<float> left, right;
};

// Renders a short phrase; `blockSizes` decides how the host would slice it.
Render renderPhrase (SynthEngine& e, int totalSamples, augur::Random* blockRng, int fixedBlock)
{
    Render r;
    r.left.assign (static_cast<size_t> (totalSamples), 0.0f);
    r.right.assign (static_cast<size_t> (totalSamples), 0.0f);

    struct Ev { int at; int note; bool on; };
    const Ev events[] = { { 100, 60, true }, { 3000, 64, true }, { 5000, 67, true }, { 20000, 60, false },
                          { 26000, 64, false }, { 30000, 67, false }, { 31000, 72, true }, { 40000, 72, false } };

    int pos = 0;
    size_t nextEvent = 0;
    while (pos < totalSamples)
    {
        int block = blockRng != nullptr ? 1 + static_cast<int> (blockRng->nextFloat() * 700.0f) : fixedBlock;
        block = std::min (block, totalSamples - pos);

        // Split at events exactly like the plugin does.
        int done = 0;
        while (done < block)
        {
            while (nextEvent < std::size (events) && events[nextEvent].at == pos + done)
            {
                const auto& ev = events[nextEvent++];
                if (ev.on)
                    e.noteOn (ev.note, 0.8f);
                else
                    e.noteOff (ev.note);
            }
            int len = block - done;
            if (nextEvent < std::size (events))
                len = std::min (len, events[nextEvent].at - (pos + done));
            e.process (r.left.data() + pos + done, r.right.data() + pos + done, len);
            done += len;
        }
        pos += block;
    }
    return r;
}

SynthParams richPatch()
{
    SynthParams p;
    p.osc1Pulse = true;
    p.osc2Tri = true;
    p.osc1Sync = true;
    p.mixNoise = 0.1f;
    p.resonance = 0.7f;
    p.pmOn = true;
    p.pmFilterEnv = 0.3f;
    p.pmOsc2 = 0.2f;
    p.pmFilter = true;
    p.matrix[0] = { augur::ModSource::Lfo, augur::ModDest::FilterCutoff, 0.4f };
    p.matrix[1] = { augur::ModSource::Noise, augur::ModDest::Osc2Pw, 0.2f };
    for (auto id : { augur::rack::FxId::chorus, augur::rack::FxId::delay, augur::rack::FxId::reverb })
        p.fx.on[static_cast<size_t> (id)] = true;
    p.analogAge = 0.8f;
    return p;
}
} // namespace

TEST_CASE ("Output is bit-identical no matter how the host slices blocks", "[engine][determinism]")
{
    const double sr = GENERATE (44100.0, 96000.0);
    auto a = std::make_unique<SynthEngine>();
    auto b = std::make_unique<SynthEngine>();
    a->prepare (sr);
    b->prepare (sr);
    a->setParams (richPatch());
    b->setParams (richPatch());

    augur::Random blockRng (99);
    const auto ra = renderPhrase (*a, 48000, nullptr, 512);
    const auto rb = renderPhrase (*b, 48000, &blockRng, 0);

    float maxDiff = 0.0f;
    for (size_t i = 0; i < ra.left.size(); ++i)
        maxDiff = std::max ({ maxDiff, std::abs (ra.left[i] - rb.left[i]), std::abs (ra.right[i] - rb.right[i]) });
    CHECK (maxDiff == 0.0f);
}

TEST_CASE ("Engine renders sound at every sample rate and returns to silence", "[engine][samplerate]")
{
    const double sr = GENERATE (from_range (std::begin (augur::test::sampleRates), std::end (augur::test::sampleRates)));
    auto e = std::make_unique<SynthEngine>();
    e->prepare (sr);
    SynthParams p = richPatch();
    p.fx.on.fill (false);
    p.analogAge = 0.0f; // no noise floor, so silence is exact
    p.aenvR = 0.05f;
    e->setParams (p);

    const auto r = renderPhrase (*e, static_cast<int> (sr * 1.5), nullptr, 256);
    float peak = 0.0f;
    for (size_t i = 0; i < r.left.size(); ++i)
    {
        REQUIRE (std::isfinite (r.left[i]));
        REQUIRE (std::isfinite (r.right[i]));
        peak = std::max (peak, std::abs (r.left[i]));
    }
    CHECK (peak > 0.02f);
    CHECK (peak < 2.0f);

    const auto tailStart = r.left.size() - static_cast<size_t> (0.05 * sr);
    CHECK (augur::test::rms (r.left, tailStart) < 1e-4);
}

TEST_CASE ("Poly mode never uses more voices than VOICES", "[engine][voices]")
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    SynthParams p;
    p.voiceCount = 5;
    p.aenvR = 2.0f;
    e->setParams (p);

    std::vector<float> l (64), r (64);
    e->process (l.data(), r.data(), 64);
    for (int n = 0; n < 8; ++n)
        e->noteOn (48 + n, 1.0f);
    e->process (l.data(), r.data(), 64);

    int active = 0;
    for (int v = 0; v < SynthEngine::maxVoices; ++v)
        active += e->getVoiceLevel (v) > 0.0f ? 1 : 0;
    CHECK (active == 5);
}

TEST_CASE ("Each sounding voice reports its note for the displays, a silent one -1", "[engine][voices]")
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    SynthParams p;
    p.voiceCount = 5;
    e->setParams (p);
    std::vector<float> l (256), r (256);
    for (int v = 0; v < SynthEngine::maxVoices; ++v)
        CHECK (e->getVoiceNote (v) == -1);
    e->noteOn (60, 1.0f);
    e->noteOn (67, 1.0f);
    e->process (l.data(), r.data(), 256);
    int found60 = 0, found67 = 0, silent = 0;
    for (int v = 0; v < SynthEngine::maxVoices; ++v)
    {
        const int n = e->getVoiceNote (v);
        found60 += n == 60 ? 1 : 0;
        found67 += n == 67 ? 1 : 0;
        silent += n == -1 ? 1 : 0;
    }
    CHECK (found60 == 1);
    CHECK (found67 == 1);
    CHECK (silent == SynthEngine::maxVoices - 2);
}

TEST_CASE ("The arpeggiator reports each step it plays and LFO 2 its phase, for the displays", "[engine][arp]")
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    SynthParams p;
    p.arpOn = true;
    p.arpRate = 5; // 1/16: at 120 BPM a step every 125 ms
    p.lfo2Rate = 2.0f;
    e->setParams (p);
    e->setTransport (120.0, false, 0.0);
    CHECK (e->getArpStep().note == -1);
    std::vector<float> l (480), r (480);
    e->process (l.data(), r.data(), 480);
    e->noteOn (64, 0.8f);
    for (int block = 0; block < 100; ++block) // one second
        e->process (l.data(), r.data(), 480);
    const auto step = e->getArpStep();
    CHECK (step.note == 64);
    CHECK (step.count >= 7u);
    CHECK (step.count <= 9u);
    // LFO 2 at 2 Hz: 1.01 s in, its phase has turned about twice (0.02 past a whole cycle).
    CHECK (e->getLfo2Phase() >= 0.0f);
    CHECK (e->getLfo2Phase() < 1.0f);
    CHECK (std::abs (e->getLfo2Phase() - 0.02f) < 0.02f);
}

TEST_CASE ("Sustain pedal holds released notes until it is lifted", "[engine][midi]")
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    SynthParams p;
    p.aenvR = 0.01f;
    p.analogAge = 0.0f;
    e->setParams (p);

    std::vector<float> l (4800), r (4800);
    e->setSustain (true);
    e->noteOn (60, 1.0f);
    e->process (l.data(), r.data(), 4800);
    e->noteOff (60);
    e->process (l.data(), r.data(), 4800);
    CHECK (augur::test::rms (l, 2400) > 0.01);

    e->setSustain (false);
    for (int i = 0; i < 5; ++i)
        e->process (l.data(), r.data(), 4800);
    CHECK (augur::test::rms (l) < 1e-4);
}

namespace
{
SynthParams bareOscillator()
{
    SynthParams p;
    p.mixOsc1 = 1.0f;
    p.mixOsc2 = 0.0f;
    p.mixDrive = 0.0f;
    p.cutoffHz = 20000.0f;
    p.resonance = 0.0f;
    p.envAmount = 0.0f;
    p.keytrack = 0;
    p.aenvA = 0.001f;
    p.aenvS = 1.0f;
    p.analogAge = 0.0f;
    p.voiceDetune = 0.0f;
    p.lfoAmount = 0.0f;
    return p;
}

double playAndMeasure (SynthEngine& e, int note, double seconds, double sr)
{
    e.noteOn (note, 1.0f);
    std::vector<float> l (static_cast<size_t> (seconds * sr)), r (l.size());
    e.process (l.data(), r.data(), static_cast<int> (l.size()));
    e.noteOff (note);
    return augur::test::measureFrequency (l, sr, static_cast<size_t> (0.1 * sr));
}
} // namespace

TEST_CASE ("Played pitch after autotune is within the Prophet's tuning resolution", "[engine][autotune]")
{
    const int model = GENERATE (0, 1);
    constexpr double sr = 48000.0;
    auto e = std::make_unique<SynthEngine>();
    e->prepare (sr);
    auto p = bareOscillator();
    p.oscModel = model;
    e->setParams (p);

    for (const int note : { 36, 60, 84 })
    {
        const double f = playAndMeasure (*e, note, 1.0, sr);
        const double cents = 1200.0 * std::log2 (f / (440.0 * std::exp2 ((note - 69) / 12.0)));
        INFO ("model " << model << " note " << note << ": " << cents << " cents");
        CHECK (std::abs (cents) < 2.0);
    }
}

TEST_CASE ("OSC B LO FREQ drops 7.5 octaves (service manual 2-4)", "[engine]")
{
    constexpr double sr = 48000.0;
    auto e = std::make_unique<SynthEngine>();
    e->prepare (sr);
    auto p = bareOscillator();
    p.mixOsc1 = 0.0f;
    p.mixOsc2 = 1.0f;
    p.osc2LoFreq = true;
    p.osc2Kbd = false;
    e->setParams (p);

    // At 1.4 Hz the output DC blocker reshapes the ramp, so time the saw's reset edges instead.
    e->noteOn (60, 1.0f);
    std::vector<float> l (static_cast<size_t> (8.0 * sr)), r (l.size());
    e->process (l.data(), r.data(), static_cast<int> (l.size()));
    std::vector<size_t> resets;
    for (size_t n = 1; n < l.size(); ++n)
        if (l[n] - l[n - 1] < -0.05f && (resets.empty() || n - resets.back() > 1000))
            resets.push_back (n);
    REQUIRE (resets.size() >= 4);
    const double period = static_cast<double> (resets.back() - resets[1]) / static_cast<double> (resets.size() - 2) / sr;
    CHECK_THAT (1.0 / period, Catch::Matchers::WithinRel (261.6255653 / std::exp2 (7.5), 0.01));
}

TEST_CASE ("Even the first note carries no DC thump into the VCA", "[engine][dc]")
{
    constexpr double sr = 48000.0;
    auto e = std::make_unique<SynthEngine>();
    e->prepare (sr);
    SynthParams p;
    p.cutoffHz = 25.0f; // closed: only a DC step could get through
    p.envAmount = 0.0f;
    p.resonance = 0.0f;
    p.mixOsc2 = 0.0f;
    p.osc1Pulse = true;
    p.aenvA = 0.001f;
    p.aenvR = 0.05f;
    p.levelDb = 0.0f;
    p.analogAge = 0.0f;
    p.voiceCount = 1;
    e->setParams (p);

    e->warmUp(); // what the plugin does in prepareToPlay / after a preset or session change

    std::vector<float> l (static_cast<size_t> (2.0 * sr)), r (l.size());
    e->noteOn (69, 1.0f); // the very first note
    e->process (l.data(), r.data(), static_cast<int> (0.3 * sr));
    float peak = 0.0f;
    size_t at = 0;
    for (size_t n = 0; n < static_cast<size_t> (0.3 * sr); ++n)
        if (std::abs (l[n]) > peak)
        {
            peak = std::abs (l[n]);
            at = n;
        }
    INFO ("peak " << 20.0 * std::log10 (peak + 1e-12) << " dBFS at " << 1000.0 * static_cast<double> (at) / sr << " ms");
    // Measured -60.9 dBFS before the 24 kHz guard filter (D-049), -58.6 with it: inaudible at full level with the
    // filter closed. The bug this guards against was a thump tens of dB louder.
    CHECK (peak < 0.0015f); // < -56.5 dBFS at full level
}

TEST_CASE ("Notes in the very first block use the current VOICES setting", "[engine][voices]")
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    SynthParams p;
    p.voiceCount = 8;
    p.aenvS = 1.0f;
    e->setParams (p);
    for (int n = 0; n < 8; ++n)
        e->noteOn (48 + n, 1.0f); // before any audio has been processed
    std::vector<float> l (2048), r (2048);
    e->process (l.data(), r.data(), 2048);

    int active = 0;
    for (int v = 0; v < SynthEngine::maxVoices; ++v)
        active += e->getVoiceLevel (v) > 0.0f ? 1 : 0;
    CHECK (active == 8);

    // Lowering VOICES releases only the voices that no longer exist.
    p.voiceCount = 6;
    e->setParams (p);
    e->noteOn (80, 1.0f);
    for (int b = 0; b < 30; ++b)
        e->process (l.data(), r.data(), 2048);
    int sustaining = 0;
    for (int v = 0; v < 6; ++v)
        sustaining += e->getVoiceLevel (v) > 0.5f ? 1 : 0;
    CHECK (sustaining == 6);
}

TEST_CASE ("Quality modes pick the right internal rate", "[engine][quality]")
{
    CHECK (SynthEngine::oversamplingFor (0, 48000.0) == 1);
    CHECK (SynthEngine::oversamplingFor (1, 44100.0) == 2);
    CHECK (SynthEngine::oversamplingFor (1, 48000.0) == 2);
    CHECK (SynthEngine::oversamplingFor (2, 48000.0) == 4);
    CHECK (SynthEngine::oversamplingFor (1, 96000.0) == 1);
    CHECK (SynthEngine::oversamplingFor (2, 96000.0) == 2);
    CHECK (SynthEngine::oversamplingFor (2, 192000.0) == 1);
}

TEST_CASE ("Every quality mode renders deterministically", "[engine][quality]")
{
    const int factor = GENERATE (1, 2, 4);
    SynthParams p;
    p.resonance = 0.7f;
    p.mixDrive = 0.8f;
    const auto render = [&] (augur::Random* rng) {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0, SynthEngine::defaultUnitSeed, factor);
        e->setParams (p);
        e->noteOn (60, 0.9f);
        e->noteOn (67, 0.9f);
        std::vector<float> l (24000), r (24000);
        int pos = 0;
        while (pos < 24000)
        {
            int len = rng != nullptr ? 1 + static_cast<int> (rng->nextFloat() * 700.0f) : 480;
            len = std::min (len, 24000 - pos);
            e->process (l.data() + pos, r.data() + pos, len);
            pos += len;
        }
        return l;
    };
    augur::Random rng (21);
    const auto a = render (nullptr);
    INFO ("oversampling x" << factor);
    REQUIRE (a == render (&rng));
    CHECK (augur::test::rms (a, 4800) > 0.01);
    for (float v : a)
        REQUIRE (std::isfinite (v));
}

namespace
{
double worstNonHarmonic (const SynthParams& p, int factor, int note, double maxHz)
{
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0, SynthEngine::defaultUnitSeed, factor);
    e->setParams (p);
    e->noteOn (note, 1.0f);
    std::vector<float> l (48000 + 65536), r (l.size());
    e->process (l.data(), r.data(), static_cast<int> (l.size()));
    // f0 from the spectral peak near the note (parabolic interpolation): zero crossings are ambiguous
    // on a resonant waveform.
    const auto db = augur::test::spectrumDb (l, 48000, 65536);
    const double binHz = 48000.0 / 65536.0;
    const double nominal = 440.0 * std::exp2 ((note - 69) / 12.0);
    std::size_t peak = 0;
    for (auto b = static_cast<std::size_t> (nominal * 0.97 / binHz); b < static_cast<std::size_t> (nominal * 1.03 / binHz); ++b)
        if (peak == 0 || db[b] > db[peak])
            peak = b;
    const double a = db[peak - 1], c = db[peak], d = db[peak + 1];
    const double f0 = (static_cast<double> (peak) + 0.5 * (a - d) / (a - 2.0 * c + d)) * binHz;
    return augur::test::worstAliasDb (l, 48000.0, f0, maxHz, 48000, 65536);
}

SynthParams drivenFilter()
{
    SynthParams p;
    p.mixOsc2 = 0.0f;
    p.mixDrive = 1.0f;
    p.envAmount = 0.0f;
    p.aenvS = 1.0f;
    p.analogAge = 0.0f;
    p.voiceDetune = 0.0f;
    return p;
}
} // namespace

TEST_CASE ("A resonant filter keytracked past the top of its range adds no audible non-harmonic tones", "[engine][filter][regression]")
{
    // Regression: the cutoff used to pin at 0.45 x the internal rate (43 kHz in GREAT), where the
    // resonance rang ultrasonically and intermodulated with the note into an audible, "crushed"
    // non-harmonic tone (6.6 kHz at -9 dB for this patch). It now stops at the instrument's 20 kHz.
    auto p = drivenFilter();
    p.cutoffHz = 9000.0f;
    p.resonance = 0.85f; // above the self-oscillation threshold
    const int factor = GENERATE (2, 4);
    const double worst = worstNonHarmonic (p, factor, 91, 15000.0);
    std::printf ("keytracked resonant filter x%d: worst non-harmonic below 15 kHz %.1f dB\n", factor, worst);
    // Measured -49 / -43 dB (was -9 dB in GREAT before the fix). The filter self-oscillates at the top of its
    // range here, louder than the note, and locks to the note's 12th harmonic; what remains are its sidebands.
    // The fully converged solution of the same equations gives -35 / -32 dB in isolation (D-045): the -61 dB
    // measured with the old one-step solver came from its lag detuning the self-oscillation, not from the circuit.
    CHECK (worst < -36.0);
}

TEST_CASE ("DIVINE lowers the filter's fold-back compared with ECO", "[engine][quality][aliasing]")
{
    // A high note through a resonant (not self-oscillating), hard-driven filter: the nonlinear stages
    // create harmonics above Nyquist; more internal rate leaves less of them folded into the band.
    auto p = drivenFilter();
    p.cutoffHz = 5000.0f;
    p.resonance = 0.6f;
    p.keytrack = 0;
    const double eco = worstNonHarmonic (p, 1, 91, 20000.0), great = worstNonHarmonic (p, 2, 91, 20000.0),
                 divine = worstNonHarmonic (p, 4, 91, 20000.0);
    std::printf ("driven filter fold-back: ECO %.1f dB, GREAT %.1f dB, DIVINE %.1f dB\n", eco, great, divine);
    // Since the 24 kHz guard filter (D-049) GREAT already reaches the same floor as DIVINE (-61.6 / -61.2 dB, ECO
    // -31.9): what folds back came from the oscillators' ultrasonic content, which the guard keeps out.
    CHECK (great < eco - 20.0);
    CHECK (divine < eco - 20.0);
    CHECK (std::abs (divine - great) < 3.0);
}

TEST_CASE ("Diagnostic: strongest spectral peaks of the driven filter per quality", "[.diag]")
{
    SynthParams p;
    p.mixOsc2 = 0.0f;
    p.cutoffHz = 9000.0f;
    p.resonance = 0.85f;
    p.mixDrive = 1.0f;
    p.envAmount = 0.0f;
    p.aenvS = 1.0f;
    p.analogAge = 0.0f;
    p.voiceDetune = 0.0f;
    for (int factor : { 1, 2, 4 })
    {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0, SynthEngine::defaultUnitSeed, factor);
        e->setParams (p);
        e->noteOn (91, 1.0f);
        std::vector<float> l (48000 + 65536), r (l.size());
        e->process (l.data(), r.data(), static_cast<int> (l.size()));
        const auto db = augur::test::spectrumDb (l, 48000, 65536);
        const double binHz = 48000.0 / 65536.0;
        std::vector<std::pair<double, double>> peaks;
        for (std::size_t b = 2; b + 2 < db.size(); ++b)
            if (db[b] > db[b - 1] && db[b] >= db[b + 1] && db[b] > -80.0)
                peaks.push_back ({ db[b], static_cast<double> (b) * binHz });
        std::sort (peaks.begin(), peaks.end(), [] (auto& a, auto& b) { return a.first > b.first; });
        std::printf ("x%d:", factor);
        for (std::size_t i = 0; i < std::min<std::size_t> (12, peaks.size()); ++i)
            std::printf (" %.0fHz/%.1f", peaks[i].second, peaks[i].first);
        std::printf ("\n");
    }
}

TEST_CASE ("DUO plays two detuned voices per note and releases both", "[engine][voices]")
{
    SynthParams p;
    p.voiceMode = 1;
    p.voiceCount = 8;
    p.voiceDetune = 1.0f;
    p.aenvR = 0.01f;
    auto e = std::make_unique<SynthEngine>();
    e->prepare (48000.0);
    e->setParams (p);
    std::vector<float> l (4800), r (4800);
    const auto active = [&] {
        int n = 0;
        for (int v = 0; v < SynthEngine::maxVoices; ++v)
            n += e->getVoiceLevel (v) > 0.0f ? 1 : 0;
        return n;
    };

    e->noteOn (60, 0.8f);
    e->process (l.data(), r.data(), 4800);
    CHECK (active() == 2);
    e->noteOn (64, 0.8f);
    e->process (l.data(), r.data(), 4800);
    CHECK (active() == 4);
    e->noteOff (60);
    e->noteOff (64);
    for (int i = 0; i < 20; ++i)
        e->process (l.data(), r.data(), 4800);
    CHECK (active() == 0);
}

TEST_CASE ("Voice trims detune and re-voice individual voices", "[engine][voices]")
{
    SynthParams p;
    p.mixOsc2 = 0.0f;
    p.cutoffHz = 20000.0f;
    p.resonance = 0.0f;
    p.envAmount = 0.0f;
    p.aenvS = 1.0f;
    p.analogAge = 0.0f;
    p.voiceDetune = 0.0f;
    p.voiceCount = 1; // the first note always lands on voice 1
    const auto pitchOf = [&] (const SynthParams& q) {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0);
        e->setParams (q);
        e->noteOn (57, 1.0f);
        std::vector<float> l (48000), r (48000);
        e->process (l.data(), r.data(), 48000);
        return augur::test::measureFrequency (l, 48000.0, 24000);
    };
    const double base = pitchOf (p);
    auto q = p;
    q.trimTune[0] = 50.0f;
    const double trimmed = pitchOf (q);
    CHECK_THAT (1200.0 * std::log2 (trimmed / base), Catch::Matchers::WithinAbs (50.0, 2.0));
    q = p;
    q.trimTune[1] = 50.0f; // another voice's trim leaves voice 1 alone
    CHECK_THAT (1200.0 * std::log2 (pitchOf (q) / base), Catch::Matchers::WithinAbs (0.0, 1.0));
}

TEST_CASE ("Oscillator octave switches move the pitch by whole octaves", "[engine][osc]")
{
    SynthParams p;
    p.mixOsc2 = 0.0f;
    p.cutoffHz = 20000.0f;
    p.resonance = 0.0f;
    p.envAmount = 0.0f;
    p.aenvS = 1.0f;
    p.analogAge = 0.0f;
    p.voiceDetune = 0.0f;
    const auto pitchOf = [] (const SynthParams& q) {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0);
        e->setParams (q);
        e->noteOn (57, 1.0f);
        std::vector<float> l (48000), r (48000);
        e->process (l.data(), r.data(), 48000);
        return augur::test::measureFrequency (l, 48000.0, 24000);
    };
    const double base = pitchOf (p);
    for (int oct : { -2, -1, 1, 2 })
    {
        auto q = p;
        q.osc1Octave = oct;
        INFO ("octave " << oct);
        CHECK_THAT (std::log2 (pitchOf (q) / base), Catch::Matchers::WithinAbs (static_cast<double> (oct), 0.003));
    }
}

TEST_CASE ("A sound changed right after a released note starts from silence; a held note keeps sounding", "[engine][presets]")
{
    // A fast sound plays a note and lets it go; a slow-attack pad with a long release is loaded at once (the
    // processor's sound change: settings, warm-up, tails cleared). Its first note must rise as on a fresh engine,
    // not from the first sound's tail.
    SynthParams fast, slow;
    fast.aenvA = 0.002f;
    fast.aenvR = 3.0f;
    slow.aenvA = 1.0f;
    slow.aenvR = 4.0f;
    const auto firstHalfSecond = [] (const SynthParams* before, const SynthParams& after, bool hold) {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0);
        std::vector<float> l (24000), r (24000);
        if (before != nullptr)
        {
            e->setParams (*before);
            e->warmUp();
            e->noteOn (48, 1.0f);
            e->process (l.data(), r.data(), 9600);
            if (! hold)
                e->noteOff (48);
            e->process (l.data(), r.data(), 480);
        }
        e->setParams (after);
        e->warmUp();
        e->clearTails();
        if (hold) // the held note sounds on through the change
        {
            e->process (l.data(), r.data(), 4800);
            double held = 0.0;
            for (int i = 0; i < 4800; ++i)
                held += static_cast<double> (l[static_cast<size_t> (i)]) * l[static_cast<size_t> (i)];
            return held;
        }
        e->noteOn (55, 1.0f);
        e->process (l.data(), r.data(), 24000);
        double sum = 0.0;
        for (float v : l)
            sum += static_cast<double> (v) * v;
        return sum;
    };
    const double fresh = firstHalfSecond (nullptr, slow, false), afterTail = firstHalfSecond (&fast, slow, false);
    CHECK (10.0 * std::log10 (afterTail / fresh) < 0.5);
    CHECK (firstHalfSecond (&fast, slow, true) > 1.0e-3); // a held key is not cut
}

TEST_CASE ("After warm-up a new sound plays at its own level from the first sample", "[engine][presets]")
{
    // Load "sound A" (loud), warm up, then "sound B" (quiet) + warm up: the first note of B must not
    // glide down from A's level.
    SynthParams loud, quiet;
    loud.levelDb = 0.0f;
    quiet.levelDb = -20.0f;
    const auto firstPeak = [] (const SynthParams& before, const SynthParams& after) {
        auto e = std::make_unique<SynthEngine>();
        e->prepare (48000.0);
        e->setParams (before);
        e->warmUp();
        e->setParams (after);
        e->warmUp();
        e->noteOn (60, 1.0f);
        std::vector<float> l (4800), r (4800);
        e->process (l.data(), r.data(), 4800);
        float peak = 0.0f;
        for (int i = 0; i < 960; ++i) // first 20 ms
            peak = std::max (peak, std::abs (l[static_cast<size_t> (i)]));
        return peak;
    };
    CHECK_THAT (firstPeak (loud, quiet), Catch::Matchers::WithinRel (firstPeak (quiet, quiet), 0.02f));
}
