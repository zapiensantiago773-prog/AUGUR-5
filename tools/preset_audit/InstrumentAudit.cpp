// --audit-instrument [report.txt]: AUGUR-5 checked through the real plugin, as a player hears it (D-070).
//
//  1. KNOBS. Every parameter is moved across its range from the Init sound, with whatever it needs in order to act
//     switched on first (its effect on, the LFO routed, the pulse wave chosen for PULSE WIDTH, a second note for GLIDE,
//     pitch bend for the bend ranges, eight voices for the trims...). Each setting must change what comes out, measured
//     on the spectrum, the level, the level over time, the stereo width and the balance; nothing may go non-finite.
//  2. OSCILLATORS. Pitch across the keyboard (A and B), the harmonics of each wave (saw, pulse, triangle), pulse width,
//     octave / semitone / fine, sync, LO FREQ, KBD off, A + B never cancelling, the noise, the filter's self-oscillation
//     following the keyboard.
//  3. PHASE. Every factory sound: the L/R correlation, the loss of a mono sum, and the bass (below 150 Hz): never in
//     opposition, never losing more in mono than voices panned in phase do (the pan law, 3 dB; D-057's measure).

#include "InstrumentAudit.h"

#include "PackAnalysis.h"
#include "ParameterLayout.h"
#include "Parameters.h"
#include "PluginProcessor.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <functional>
#include <map>
#include <vector>

namespace
{
namespace P = augur5::params;
constexpr double sr = 48000.0;
constexpr int block = 256;

struct Take
{
    std::vector<float> L, R;
    bool finite = true;
    float peak = 0.0f;
};

// What a parameter needs in order to act, and how to play it.
struct Scenario
{
    std::vector<int> notes { 48, 55, 64 };
    double seconds = 1.4, hold = 0.9;
    float velocity = 0.8f;
    bool offline = false;
    std::function<void (juce::MidiBuffer&, int)> extra; // more MIDI, by block index
};

class Rig
{
public:
    Rig() : base (createPluginFilter()), proc (*dynamic_cast<Augur5Processor*> (base.get()))
    {
        proc.setPlayConfigDetails (0, 2, sr, block);
        proc.prepareToPlay (sr, block);
    }

    // The Init sound with no drift: every difference is the parameter's.
    void init()
    {
        auto& presets = proc.getPresets();
        presets.loadFactory (presets.findFactory ("Init"));
        set (P::analog_age, 0.0f);
    }
    void loadFactory (int index) { proc.getPresets().loadFactory (index); }
    juce::RangedAudioParameter* param (const juce::String& id) { return proc.getParameters().getParameter (id); }
    void set (const juce::String& id, float plain)
    {
        if (auto* p = param (id))
            p->setValueNotifyingHost (p->convertTo0to1 (plain));
    }
    void setNorm (const juce::String& id, float n)
    {
        if (auto* p = param (id))
            p->setValueNotifyingHost (n);
    }
    Augur5Processor& processor() { return proc; }

    Take play (const Scenario& s)
    {
        proc.setNonRealtime (s.offline);
        proc.prepareToPlay (sr, block); // the same start for every take: fresh voices, no tails
        Take take;
        juce::AudioBuffer<float> buffer (2, block);
        const int blocks = static_cast<int> (s.seconds * sr / block);
        const int offAt = static_cast<int> (s.hold * sr / block);
        for (int k = 0; k < blocks; ++k)
        {
            juce::MidiBuffer midi;
            if (k == 0)
            {
                // Every take from the same controllers: a bend, pressure or wheel left by the take before must not stay.
                midi.addEvent (juce::MidiMessage::pitchWheel (1, 8192), 0);
                midi.addEvent (juce::MidiMessage::channelPressureChange (1, 0), 0);
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 1, 0), 0);
                midi.addEvent (juce::MidiMessage::controllerEvent (1, 64, 0), 0);
                for (int n : s.notes)
                    midi.addEvent (juce::MidiMessage::noteOn (1, n, s.velocity), 0);
            }
            if (k == offAt)
                for (int n : s.notes)
                    midi.addEvent (juce::MidiMessage::noteOff (1, n), 0);
            if (s.extra)
                s.extra (midi, k);
            buffer.clear();
            proc.processBlock (buffer, midi);
            for (int i = 0; i < block; ++i)
            {
                const float l = buffer.getSample (0, i), r = buffer.getSample (1, i);
                take.finite = take.finite && std::isfinite (l) && std::isfinite (r);
                take.peak = std::max ({ take.peak, std::abs (l), std::abs (r) });
                take.L.push_back (l);
                take.R.push_back (r);
            }
        }
        juce::MidiBuffer off;
        off.addEvent (juce::MidiMessage::allNotesOff (1), 0);
        buffer.clear();
        proc.processBlock (buffer, off);
        proc.setNonRealtime (false);
        return take;
    }

private:
    std::unique_ptr<juce::AudioProcessor> base;
    Augur5Processor& proc;
};

double dbOf (double power) { return 10.0 * std::log10 (power + 1.0e-20); }

// The magnitude spectrum of a stretch of a signal (Hann, averaged over frames of n), in power per bin.
std::vector<double> spectrum (const std::vector<float>& x, size_t from, size_t to, size_t n)
{
    std::vector<double> power (n / 2, 0.0);
    int frames = 0;
    for (size_t start = from; start + n <= to; start += n / 2)
    {
        std::vector<std::complex<double>> a (n);
        for (size_t i = 0; i < n; ++i)
            a[i] = x[start + i] * (0.5 - 0.5 * std::cos (2.0 * juce::MathConstants<double>::pi * static_cast<double> (i) / static_cast<double> (n)));
        packaudit::fft (a);
        for (size_t b = 0; b < n / 2; ++b)
            power[b] += std::norm (a[b]);
        ++frames;
    }
    for (auto& p : power)
        p /= juce::jmax (1, frames);
    return power;
}

// What a take sounds like, for comparing two takes.
struct Features
{
    std::array<double, 40> bands {}; // dB, log bands 30 Hz .. 18 kHz, of the mono sum while the notes are held
    std::array<double, 24> env {};   // dB, the level over the whole take
    double level = 0.0, width = 0.0, balance = 0.0;
};

Features features (const Take& t, double hold)
{
    Features f;
    const size_t n = t.L.size();
    std::vector<float> mono (n);
    double l2 = 0.0, r2 = 0.0, side = 0.0, mid = 0.0;
    for (size_t i = 0; i < n; ++i)
    {
        mono[i] = 0.5f * (t.L[i] + t.R[i]);
        l2 += static_cast<double> (t.L[i]) * t.L[i];
        r2 += static_cast<double> (t.R[i]) * t.R[i];
        const double s = 0.5 * (t.L[i] - t.R[i]);
        side += s * s;
        mid += static_cast<double> (mono[i]) * mono[i];
    }
    f.level = dbOf ((l2 + r2) / (2.0 * static_cast<double> (n)));
    f.width = dbOf (side) - dbOf (mid);
    f.balance = dbOf (l2) - dbOf (r2);
    const size_t held = std::min (n, static_cast<size_t> (hold * sr));
    const auto p = spectrum (mono, std::min (held, static_cast<size_t> (0.1 * sr)), held, 4096);
    const double binHz = sr / 4096.0;
    for (size_t b = 0; b < f.bands.size(); ++b)
    {
        const double lo = 30.0 * std::pow (600.0, static_cast<double> (b) / static_cast<double> (f.bands.size()));
        const double hi = 30.0 * std::pow (600.0, static_cast<double> (b + 1) / static_cast<double> (f.bands.size()));
        double acc = 0.0;
        for (size_t k = static_cast<size_t> (lo / binHz); k <= static_cast<size_t> (hi / binHz) && k < p.size(); ++k)
            acc += p[k];
        f.bands[b] = std::max (-100.0, dbOf (acc));
    }
    const size_t seg = n / f.env.size();
    for (size_t e = 0; e < f.env.size(); ++e)
    {
        double acc = 0.0;
        for (size_t i = e * seg; i < (e + 1) * seg; ++i)
            acc += static_cast<double> (mono[i]) * mono[i];
        f.env[e] = std::max (-100.0, dbOf (acc / static_cast<double> (std::max<size_t> (1, seg))));
    }
    return f;
}

// How far apart two takes sound, in dB: the largest of the spectrum's, the level's, the envelope's, the width's and the
// balance's differences (the spectrum and envelope as an RMS over their bands / segments).
double distance (const Features& a, const Features& b)
{
    double spec = 0.0, env = 0.0;
    for (size_t i = 0; i < a.bands.size(); ++i)
        spec += (a.bands[i] - b.bands[i]) * (a.bands[i] - b.bands[i]);
    for (size_t i = 0; i < a.env.size(); ++i)
        env += (a.env[i] - b.env[i]) * (a.env[i] - b.env[i]);
    spec = std::sqrt (spec / static_cast<double> (a.bands.size()));
    env = std::sqrt (env / static_cast<double> (a.env.size()));
    return std::max ({ spec, env, std::abs (a.level - b.level), std::abs (a.width - b.width), std::abs (a.balance - b.balance) });
}

int indexOf (const juce::StringArray& names, const char* name) { return names.indexOf (name); }

// What each parameter needs in order to act (switched on in `rig`), and how to play it.
Scenario prepare (Rig& rig, const juce::String& id)
{
    Scenario s;
    const auto src = [] (const char* n) { return static_cast<float> (indexOf (augur5::matrixSourceNames(), n)); };
    const auto dst = [] (const char* n) { return static_cast<float> (indexOf (augur5::matrixDestNames(), n)); };
    const auto route = [&] (int slot, const char* source, const char* dest, float amount) {
        rig.set (P::mmSrc (slot), src (source));
        rig.set (P::mmDst (slot), dst (dest));
        rig.set (P::mmAmt (slot), amount);
    };
    const auto secondNote = [&s] (int note, double at) {
        s.notes = { 48 };
        s.extra = [note, at] (juce::MidiBuffer& m, int k) {
            if (k == static_cast<int> (at * sr / block))
                m.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
            if (k == static_cast<int> (0.9 * sr / block))
                m.addEvent (juce::MidiMessage::noteOff (1, note), 0);
        };
    };

    if (id == P::osc1_pw)
    {
        rig.set (P::osc1_saw, 0.0f);
        rig.set (P::osc1_pulse, 1.0f);
    }
    else if (id == P::osc2_pw)
    {
        rig.set (P::osc2_saw, 0.0f);
        rig.set (P::osc2_pulse, 1.0f);
    }
    else if (id == P::osc1_sync)
        rig.set (P::osc1_freq, 5.0f);
    else if (id == P::osc2_kbd)
        s.notes = { 72 };
    else if (id == P::sub_oct)
        rig.set (P::mix_sub, 0.8f);
    else if (id == P::flt_reso || id == P::flt_model || id == P::flt_slope || id == P::flt_mode || id == P::flt_velocity)
    {
        rig.set (P::flt_cutoff, 1000.0f);
        if (id != P::flt_reso)
            rig.set (P::flt_reso, 0.5f);
        if (id == P::flt_velocity)
            s.velocity = 0.6f;
    }
    else if (id == P::flt_keytrack)
    {
        rig.set (P::flt_cutoff, 800.0f);
        s.notes = { 36, 84 };
    }
    else if (id == P::flt_env_amt || id.startsWith ("fenv_"))
    {
        rig.set (P::flt_cutoff, 300.0f);
        if (id != P::flt_env_amt)
            rig.set (P::flt_env_amt, 0.8f);
        rig.set (P::fenv_d, 0.4f);
    }
    else if (id == P::aenv_s)
        rig.set (P::aenv_d, 0.2f);
    else if (id.startsWith ("menv_"))
    {
        route (1, "MOD ENV", "FILTER CUTOFF", 0.7f);
        rig.set (P::flt_cutoff, 500.0f);
        rig.set (P::menv_d, 0.4f);
        if (id == P::menv_r)
            rig.set (P::menv_s, 0.7f); // a release from zero changes nothing
    }
    else if (id == P::lfo_amount)
    {
        route (1, "LFO", "FILTER CUTOFF", 0.8f);
        rig.set (P::flt_cutoff, 800.0f);
        s.seconds = 2.0;
        s.hold = 1.6;
    }
    else if (id.startsWith ("lfo2_"))
    {
        route (1, "LFO 2", "FILTER CUTOFF", 0.8f);
        rig.set (P::flt_cutoff, 800.0f);
        if (id == P::lfo2_div)
            rig.set (P::lfo2_sync, 1.0f);
        if (id == P::lfo2_sync)
            rig.set (P::lfo2_rate, 5.3f); // not the default division's rate at 120 BPM
        if (id == P::lfo2_retrig)
            secondNote (55, 0.37);
        s.seconds = 2.0;
        s.hold = 1.6;
    }
    else if (id.startsWith ("lfo_"))
    {
        rig.set (P::wm_amount, 0.6f);
        rig.set (P::wm_freq_a, 1.0f);
        rig.set (P::wm_filter, 1.0f);
        rig.set (P::flt_cutoff, 800.0f);
        if (id == P::lfo_div)
            rig.set (P::lfo_sync, 1.0f);
        if (id == P::lfo_sync)
            rig.set (P::lfo_rate, 5.3f);
        s.seconds = 2.0;
        s.hold = 1.6;
    }
    else if (id.startsWith ("pm_"))
    {
        if (id != P::pm_on)
            rig.set (P::pm_on, 1.0f);
        if (id != P::pm_fenv_amt)
            rig.set (P::pm_fenv_amt, 0.5f);
        if (id != P::pm_osc2_amt)
            rig.set (P::pm_osc2_amt, 0.5f);
        if (! id.startsWith ("pm_dst"))
            rig.set (P::pm_dst_freqa, 1.0f);
        if (id == P::pm_dst_pwa) // pulse width acts on the pulse wave only
        {
            rig.set (P::osc1_saw, 0.0f);
            rig.set (P::osc1_pulse, 1.0f);
        }
    }
    else if (id.startsWith ("wm_"))
    {
        rig.set (P::flt_cutoff, 800.0f);
        if (id != P::wm_amount)
            rig.set (P::wm_amount, 0.6f);
        if (id == P::wm_amount || id == P::wm_mix)
            rig.set (P::wm_freq_a, 1.0f);
        if (id == P::wm_pw_a)
        {
            rig.set (P::osc1_saw, 0.0f);
            rig.set (P::osc1_pulse, 1.0f);
        }
        if (id == P::wm_pw_b)
        {
            rig.set (P::osc2_saw, 0.0f);
            rig.set (P::osc2_pulse, 1.0f);
        }
        s.seconds = 2.0;
        s.hold = 1.6;
    }
    else if (id.startsWith ("mm"))
    {
        const int slot = id.substring (2, 3).getIntValue();
        rig.set (P::flt_cutoff, 800.0f);
        if (id.endsWith ("_amt"))
            route (slot, "LFO", "FILTER CUTOFF", 0.0f);
        else
        {
            rig.set (P::mmAmt (slot), 0.6f);
            if (id.endsWith ("_src"))
                rig.set (P::mmDst (slot), dst ("FILTER CUTOFF"));
            else
                rig.set (P::mmSrc (slot), src ("LFO"));
        }
        s.seconds = 2.0;
        s.hold = 1.6;
    }
    else if (id == P::voice_detune)
        rig.set (P::unison, 1.0f);
    else if (id == P::voice_count)
        s.notes = { 48, 52, 55, 59, 62, 65, 69 };
    else if (id == P::spread_mode)
    {
        rig.set (P::voice_spread, 0.8f);
        s.notes = { 48, 52 };
        secondNote (60, 0.3);
        s.notes = { 48, 52 };
    }
    else if (id == P::legato || id == P::glide)
    {
        rig.set (P::unison, 1.0f);
        if (id == P::glide)
            rig.set (P::glide, 0.0f);
        secondNote (60, 0.3);
    }
    else if (id == P::analog_age)
    {
        s.notes = { 48 };
        s.seconds = 2.5;
        s.hold = 2.0;
    }
    else if (id == P::amp_velocity)
        s.velocity = 0.5f;
    else if (id == P::at_amount)
        s.extra = [] (juce::MidiBuffer& m, int k) {
            if (k == 2)
                m.addEvent (juce::MidiMessage::channelPressureChange (1, 110), 0);
        };
    else if (id == P::pb_range || id == P::pb_down)
    {
        const bool up = id == P::pb_range;
        s.extra = [up] (juce::MidiBuffer& m, int k) {
            if (k == 2)
                m.addEvent (juce::MidiMessage::pitchWheel (1, up ? 16383 : 0), 0);
        };
    }
    else if (id == P::vintage_cv)
        rig.setNorm (P::flt_cutoff, 0.5037f); // between two of the 128 steps
    else if (id == P::offline_quality)
        s.offline = true; // it acts only while the host renders offline
    else if (id.startsWith ("trim_"))
    {
        rig.set (P::voice_count, 8.0f);
        rig.set (P::flt_cutoff, 800.0f);
        s.notes = { 41, 45, 48, 52, 55, 59, 62, 65 };
    }
    else if (id.startsWith ("arp_"))
    {
        if (id != P::arp_on)
            rig.set (P::arp_on, 1.0f);
        if (id == P::arp_latch)
            s.hold = 0.3;
        s.seconds = 2.0;
        s.hold = id == P::arp_latch ? 0.3 : 1.6;
    }
    else if (id.startsWith ("delay_"))
    {
        if (id != P::delay_on)
            rig.set (P::delay_on, 1.0f);
        if (id != P::delay_mix)
            rig.set (P::delay_mix, 0.5f);
        if (id == P::delay_div)
            rig.set (P::delay_sync, 1.0f);
        if (id == P::delay_sync)
            rig.set (P::delay_time, 0.52f); // not the default division's time at 120 BPM
        s.notes = { 60 };
        s.hold = 0.2;
        s.seconds = 2.0;
    }
    else if (id.startsWith ("fuzz_"))
    {
        if (id != P::fuzz_on)
            rig.set (P::fuzz_on, 1.0f);
    }
    else if (id.startsWith ("fx_"))
    {
        // The unit: fx_echo_division -> fx_echo.
        const auto prefix = juce::String ("fx_") + id.fromFirstOccurrenceOf ("fx_", false, false).upToFirstOccurrenceOf ("_", false, false);
        if (id != prefix + "_on")
            rig.set (prefix + "_on", 1.0f);
        if (id.endsWith ("_division"))
            rig.set (prefix + "_sync", 1.0f);
        if (id == P::fx_reverb_pitch || id == P::fx_reverb_shimmer)
            rig.set (P::fx_reverb_type, 3.0f); // SHIMMER
        if (id == P::fx_echo_spring)
            rig.set (P::fx_echo_mode, 4.0f); // H1 + SPRING
        if (prefix == "fx_echo" || prefix == "fx_reverb" || prefix == "fx_flanger" || prefix == "fx_phaser" || prefix == "fx_chorus")
        {
            s.notes = { 60 };
            s.hold = 0.4;
            s.seconds = 2.2;
        }
    }
    return s;
}

// The settings to try: every step of a switch or choice (up to 16), five points across a continuous range.
std::vector<float> trials (juce::RangedAudioParameter* p)
{
    std::vector<float> v;
    const int steps = p->getNumSteps();
    if (steps >= 2 && steps <= 16)
        for (int i = 0; i < steps; ++i)
            v.push_back (static_cast<float> (i) / static_cast<float> (steps - 1));
    else
        v = { 0.0f, 0.25f, 0.5f, 0.75f, 1.0f };
    const float def = p->getValue();
    v.erase (std::remove_if (v.begin(), v.end(), [def] (float x) { return std::abs (x - def) < 0.02f; }), v.end());
    return v;
}

//==============================================================================
// Oscillator measurements.

// The frequency of the strongest peak within +-10 % of `expected`, interpolated (parabola on the log magnitude).
double peakHz (const std::vector<double>& power, size_t n, double expected)
{
    const double binHz = sr / static_cast<double> (n);
    const size_t lo = static_cast<size_t> (std::max (1.0, expected * 0.9 / binHz)), hi = std::min (power.size() - 2, static_cast<size_t> (expected * 1.1 / binHz) + 1);
    size_t best = lo;
    for (size_t k = lo; k <= hi; ++k)
        if (power[k] > power[best])
            best = k;
    const double a = std::log (power[best - 1] + 1e-30), b = std::log (power[best] + 1e-30), c = std::log (power[best + 1] + 1e-30);
    const double d = 0.5 * (a - c) / (a - 2.0 * b + c);
    return (static_cast<double> (best) + (std::isfinite (d) ? d : 0.0)) * binHz;
}

// The level of the harmonic h of f0 (its peak +-2 bins), in dB.
double harmonicDb (const std::vector<double>& power, size_t n, double f0, int h)
{
    const double binHz = sr / static_cast<double> (n);
    const size_t centre = static_cast<size_t> (std::round (f0 * h / binHz));
    double best = 0.0;
    for (size_t k = centre - 3; k <= centre + 3 && k < power.size(); ++k)
        best = std::max (best, power[k] + power[k - 1] + power[k + 1]); // the peak and its Hann skirt
    return dbOf (best);
}

double noteHz (int note) { return 440.0 * std::pow (2.0, (note - 69) / 12.0); }

} // namespace

int instrumentAudit (const juce::File& reportFile)
{
    juce::StringArray report;
    int failures = 0, warnings = 0;
    const auto line = [&report] (const juce::String& s) {
        report.add (s);
        std::printf ("%s\n", s.toRawUTF8());
    };
    const auto fail = [&] (const juce::String& s) {
        line ("FAIL  " + s);
        ++failures;
    };
    const auto warn = [&] (const juce::String& s) {
        line ("WARN  " + s);
        ++warnings;
    };

    Rig rig;

    //==========================================================================
    line ("== 1. Every parameter changes the sound (from Init, with what it needs switched on)");
    int dead = 0, weak = 0, tested = 0;
    {
        rig.init();
        Scenario plain;
        const auto a = features (rig.play (plain), plain.hold), b = features (rig.play (plain), plain.hold);
        const double floorDb = distance (a, b);
        line ("   the same take twice differs by " + juce::String (floorDb, 4) + " dB (the floor)");
        const double threshold = std::max (0.05, 4.0 * floorDb);
        for (auto* raw : rig.processor().AudioProcessor::getParameters())
        {
            auto* p = dynamic_cast<juce::RangedAudioParameter*> (raw);
            if (p == nullptr)
                continue;
            const auto id = p->getParameterID();
            if (id.startsWith ("morph_"))
                continue; // the AUGURY field moves them (--check-augury, --check-augury-gui)
            rig.init();
            const auto scenario = prepare (rig, id);
            const auto base = rig.play (scenario);
            const auto baseF = features (base, scenario.hold);
            const float def = p->getValue();
            double most = 0.0;
            juce::String worstValue;
            bool finite = base.finite;
            float peak = base.peak;
            for (const float v : trials (p))
            {
                p->setValueNotifyingHost (v);
                const auto t = rig.play (scenario);
                finite = finite && t.finite;
                peak = std::max (peak, t.peak);
                const double d = distance (baseF, features (t, scenario.hold));
                if (d > most)
                {
                    most = d;
                    worstValue = p->getCurrentValueAsText();
                }
            }
            p->setValueNotifyingHost (def);
            ++tested;
            const juce::String what = id + " (" + p->getName (40) + ")";
            if (! finite)
                fail (what + ": a setting made the output non-finite");
            if (most < threshold)
            {
                fail (what + ": no setting changes the sound (largest difference " + juce::String (most, 3) + " dB)");
                ++dead;
            }
            else if (most < 0.5)
            {
                warn (what + ": changes the sound only a little (largest " + juce::String (most, 2) + " dB)");
                ++weak;
            }
            if (peak > 1.0f)
                warn (what + ": a setting peaks at " + juce::String (20.0 * std::log10 (peak), 1) + " dBFS");
            report.add ("   " + what + ": largest difference " + juce::String (most, 2) + " dB (at " + worstValue + ")");
        }
        line ("   " + juce::String (tested) + " parameters moved: " + juce::String (dead) + " dead, " + juce::String (weak) + " weak");
    }

    //==========================================================================
    line ("== 2. Oscillators");
    {
        constexpr size_t n = 32768;
        // A clean voice: one oscillator, the filter wide open, no envelope on it, full sustain, no drift, no effects.
        const auto voice = [&] (bool a, bool b) {
            rig.init();
            rig.set (P::mix_osc1, a ? 0.8f : 0.0f);
            rig.set (P::mix_osc2, b ? 0.8f : 0.0f);
            rig.set (P::osc1_saw, 1.0f);
            rig.set (P::osc1_pulse, 0.0f);
            rig.set (P::osc2_saw, 1.0f);
            rig.set (P::osc2_tri, 0.0f);
            rig.set (P::osc2_pulse, 0.0f);
            rig.setNorm (P::flt_cutoff, 1.0f);
            rig.set (P::flt_reso, 0.0f);
            rig.set (P::flt_env_amt, 0.0f);
            rig.set (P::aenv_s, 1.0f);
            rig.set (P::hpf_cutoff, 10.0f);
            rig.set (P::voice_detune, 0.0f); // VOICE DETUNE detunes each oscillator a little on purpose: measured apart
        };
        const auto hold = [&] (int note) {
            Scenario s;
            s.notes = { note };
            s.seconds = 1.2;
            s.hold = 1.2;
            const auto t = rig.play (s);
            std::vector<float> mono (t.L.size());
            for (size_t i = 0; i < mono.size(); ++i)
                mono[i] = 0.5f * (t.L[i] + t.R[i]);
            return spectrum (mono, static_cast<size_t> (0.2 * sr), mono.size(), n);
        };
        const auto cents = [] (double measured, double expected) { return 1200.0 * std::log2 (measured / expected); };

        // Pitch across the keyboard.
        for (const bool b : { false, true })
        {
            voice (! b, b);
            juce::String row = juce::String ("   pitch, OSC ") + (b ? "B" : "A") + " (cents off):";
            double worst = 0.0;
            for (int note = 24; note <= 96; note += 12)
            {
                const double c = cents (peakHz (hold (note), n, noteHz (note)), noteHz (note));
                row << "  " << juce::MidiMessage::getMidiNoteName (note, true, true, 4) << " " << juce::String (c, 1);
                worst = std::max (worst, std::abs (c));
            }
            line (row);
            if (worst > 3.0)
                fail (juce::String ("OSC ") + (b ? "B" : "A") + " is " + juce::String (worst, 1) + " cents off somewhere on the keyboard");
        }
        // VOICE DETUNE at its default (0.3): each voice's oscillators a few cents apart, on purpose (the Prophet's
        // beating); C3 on the first voice.
        {
            juce::String row = "   VOICE DETUNE 0.3 (the default), C3:";
            for (const bool b : { false, true })
            {
                voice (! b, b);
                rig.set (P::voice_detune, 0.3f);
                row << "  OSC " << (b ? "B " : "A ") << juce::String (cents (peakHz (hold (48), n, noteHz (48)), noteHz (48)), 1) << " cents";
            }
            line (row + " (deliberate)");
        }

        // The waves' harmonics (C3, 130.8 Hz), against the ideal shapes.
        const auto shape = [&] (const juce::String& name, std::vector<std::pair<int, double>> expect, std::vector<int> quiet, double tolerance) {
            const auto p = hold (48);
            const double f0 = peakHz (p, n, noteHz (48));
            const double h1 = harmonicDb (p, n, f0, 1);
            juce::String row = "   " + name + ":";
            bool ok = true;
            for (const auto& [h, ideal] : expect)
            {
                const double rel = harmonicDb (p, n, f0, h) - h1;
                row << "  H" << h << " " << juce::String (rel, 1) << " (" << juce::String (ideal, 1) << ")";
                ok = ok && std::abs (rel - ideal) <= tolerance;
            }
            for (int h : quiet)
            {
                const double rel = harmonicDb (p, n, f0, h) - h1;
                row << "  H" << h << " " << juce::String (rel, 1) << " (quiet)";
                ok = ok && rel < -20.0;
            }
            line (row);
            if (! ok)
                fail (name + ": harmonics away from the wave's shape");
        };
        voice (true, false);
        shape ("OSC A saw", { { 2, -6.02 }, { 3, -9.54 }, { 4, -12.04 }, { 5, -13.98 } }, {}, 2.0);
        voice (true, false);
        rig.set (P::osc1_saw, 0.0f);
        rig.set (P::osc1_pulse, 1.0f);
        rig.set (P::osc1_pw, 50.0f);
        shape ("OSC A pulse 50 %", { { 3, -9.54 }, { 5, -13.98 } }, { 2, 4 }, 2.0);
        rig.set (P::osc1_pw, 25.0f);
        shape ("OSC A pulse 25 %", { { 2, -3.01 }, { 3, -9.54 } }, { 4 }, 2.0);
        voice (false, true);
        rig.set (P::osc2_saw, 0.0f);
        rig.set (P::osc2_tri, 1.0f);
        shape ("OSC B triangle", { { 3, -19.08 }, { 5, -27.96 } }, { 2, 4 }, 3.0);
        voice (false, true);
        shape ("OSC B saw", { { 2, -6.02 }, { 3, -9.54 }, { 4, -12.04 } }, {}, 2.0);

        // Octave, semitone, fine, master tune.
        const auto interval = [&] (const juce::String& name, const juce::String& id, float value, double expectCents) {
            voice (true, false);
            const double before = peakHz (hold (48), n, noteHz (48));
            rig.set (id, value);
            const double expected = before * std::pow (2.0, expectCents / 1200.0);
            const double after = peakHz (hold (48), n, expected);
            const double err = cents (after, expected);
            line ("   " + name + ": " + juce::String (cents (after, before), 1) + " cents (" + juce::String (expectCents, 0) + ")");
            if (std::abs (err) > 3.0)
                fail (name + " moves the pitch by " + juce::String (cents (after, before), 1) + " cents, not " + juce::String (expectCents, 0));
        };
        interval ("OSC A octave +1", P::osc1_oct, 1.0f, 1200.0);
        interval ("OSC A octave -1", P::osc1_oct, -1.0f, -1200.0);
        interval ("OSC A frequency +7", P::osc1_freq, 7.0f, 700.0);
        interval ("OSC A frequency -12", P::osc1_freq, -12.0f, -1200.0);
        interval ("OSC A fine +50", P::osc1_fine, 50.0f, 50.0);
        interval ("OSC A fine -50", P::osc1_fine, -50.0f, -50.0);
        interval ("master tune +100", P::master_tune, 100.0f, 100.0);

        // Sync: OSC A at +7 locked to OSC B (the master, at the note): the note's period comes back.
        {
            voice (true, false);
            rig.set (P::osc1_freq, 7.0f);
            const auto free = hold (48);
            rig.set (P::osc1_sync, 1.0f);
            const auto locked = hold (48);
            const double atNoteFree = harmonicDb (free, n, noteHz (48), 1), atNoteLocked = harmonicDb (locked, n, noteHz (48), 1);
            const double atFifthLocked = harmonicDb (locked, n, noteHz (48) * 1.4983, 1);
            line ("   sync: at the note's own frequency " + juce::String (atNoteFree, 1) + " dB free, " + juce::String (atNoteLocked, 1)
                  + " dB synced; at A's own (+7) " + juce::String (atFifthLocked, 1) + " dB synced");
            if (atNoteLocked < atNoteFree + 20.0)
                fail ("sync does not lock OSC A to OSC B's period");
        }

        // LO FREQ: OSC B leaves the audio range. KBD off: OSC B no longer follows the keys.
        {
            voice (false, true);
            const double audio = harmonicDb (hold (48), n, noteHz (48), 1);
            rig.set (P::osc2_lofreq, 1.0f);
            const double low = harmonicDb (hold (48), n, noteHz (48), 1);
            line ("   LO FREQ: OSC B at the note " + juce::String (audio, 1) + " dB, with LO FREQ " + juce::String (low, 1) + " dB");
            if (low > audio - 20.0)
                fail ("LO FREQ leaves OSC B at the note's pitch");
            voice (false, true);
            rig.set (P::osc2_kbd, 0.0f);
            const auto lowNote = hold (48), highNote = hold (60);
            // Its pitch: the strongest peak between 20 Hz and 2 kHz, the same for both notes.
            const auto strongest = [] (const std::vector<double>& p) {
                size_t best = 2;
                for (size_t k = 2; k < static_cast<size_t> (2000.0 / (sr / n)); ++k)
                    if (p[k] > p[best])
                        best = k;
                return static_cast<double> (best) * sr / n;
            };
            const double f48 = strongest (lowNote), f60 = strongest (highNote);
            line ("   KBD off: OSC B at " + juce::String (f48, 1) + " Hz under C3 and " + juce::String (f60, 1) + " Hz under C4");
            if (std::abs (cents (f60, f48)) > 10.0)
                fail ("with KBD off OSC B still follows the keys");
        }

        // A + B: two saws at the same pitch never cancel (same polarity): the sum is never quieter than A alone.
        {
            juce::String row = "   A + B against A alone:";
            double least = 100.0;
            for (int note : { 36, 48, 55, 60, 72 })
            {
                voice (true, false);
                Scenario s;
                s.notes = { note };
                s.seconds = s.hold = 1.0;
                const auto alone = features (rig.play (s), s.hold).level;
                voice (true, true);
                const auto both = features (rig.play (s), s.hold).level;
                row << "  " << juce::MidiMessage::getMidiNoteName (note, true, true, 4) << " +" << juce::String (both - alone, 1) << " dB";
                least = std::min (least, both - alone);
            }
            line (row);
            // Two saws at one pitch sum to between 0 dB (opposite phases: the fundamental cancels, the even harmonics
            // add) and +6 dB over one: below 0 dB one of them would be inverted.
            if (least < -0.3)
                fail ("OSC A and B cancel (A + B " + juce::String (least, 1) + " dB under A alone)");
        }

        // Noise: energy across the whole band.
        {
            voice (false, false);
            rig.set (P::mix_noise, 1.0f);
            Scenario s;
            s.notes = { 60 };
            s.seconds = s.hold = 1.0;
            const auto f = features (rig.play (s), s.hold);
            double lo = 0.0, hi = -200.0;
            for (size_t b = 3; b < f.bands.size() - 2; ++b)
            {
                lo = std::min (lo, f.bands[b]);
                hi = std::max (hi, f.bands[b]);
            }
            line ("   noise: bands from 50 Hz to 13 kHz between " + juce::String (lo, 1) + " and " + juce::String (hi, 1) + " dB");
            if (lo < -80.0)
                fail ("the noise leaves part of the band empty");
        }

        // The filter self-oscillating, following the keyboard (full keytrack): an octave up the keys, an octave up.
        {
            voice (false, false);
            rig.set (P::flt_reso, 1.0f);
            rig.set (P::flt_cutoff, 600.0f);
            rig.set (P::flt_keytrack, 2.0f); // FULL
            const auto strongest = [] (const std::vector<double>& p) {
                size_t best = 2;
                for (size_t k = 2; k < p.size(); ++k)
                    if (p[k] > p[best])
                        best = k;
                return static_cast<double> (best) * sr / n;
            };
            const double f48 = strongest (hold (48)), f60 = strongest (hold (60));
            line ("   filter self-oscillating: " + juce::String (f48, 1) + " Hz under C3, " + juce::String (f60, 1) + " Hz under C4 ("
                  + juce::String (cents (f60, f48), 0) + " cents apart, 1200 expected)");
            if (std::abs (cents (f60, f48) - 1200.0) > 60.0)
                warn ("the filter's self-oscillation does not follow the keyboard by octaves");
        }
    }

    //==========================================================================
    line ("== 3. Phase: every factory sound (chord C3 E3 G3 C4, 2 s)");
    {
        auto& presets = rig.processor().getPresets();
        int flagged = 0;
        double worstCorr = 1.0, worstMono = 0.0, worstBass = 1.0, worstBassMono = 0.0;
        juce::String worstCorrName, worstMonoName, worstBassName;
        for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
        {
            rig.loadFactory (i);
            Scenario s;
            s.notes = { 48, 52, 55, 60 };
            s.seconds = 2.4;
            s.hold = 1.8;
            const auto t = rig.play (s);
            const size_t len = t.L.size();
            double ll = 0.0, rr = 0.0, lr = 0.0, sum2 = 0.0;
            for (size_t k = 0; k < len; ++k)
            {
                ll += static_cast<double> (t.L[k]) * t.L[k];
                rr += static_cast<double> (t.R[k]) * t.R[k];
                lr += static_cast<double> (t.L[k]) * t.R[k];
                const double m = static_cast<double> (t.L[k]) + t.R[k];
                sum2 += m * m;
            }
            if (ll + rr < 1.0e-9)
                continue; // silent with this chord (a drum hit that ended, a held-only sound): nothing to judge
            const double corr = lr / std::sqrt (ll * rr + 1.0e-30);
            const double mono = dbOf (sum2) - dbOf (2.0 * (ll + rr)); // 0 dB for identical channels, -3 dB uncorrelated
            // The bass: below 150 Hz, from one FFT of the whole take per channel.
            size_t nfft = 1;
            while (nfft < len)
                nfft <<= 1;
            std::vector<std::complex<double>> a (nfft), b (nfft);
            for (size_t k = 0; k < len; ++k)
            {
                a[k] = t.L[k];
                b[k] = t.R[k];
            }
            packaudit::fft (a);
            packaudit::fft (b);
            double bl = 0.0, br = 0.0, bx = 0.0, all = 0.0;
            const size_t top = static_cast<size_t> (150.0 / (sr / static_cast<double> (nfft)));
            for (size_t k = 1; k < nfft / 2; ++k)
            {
                all += std::norm (a[k]) + std::norm (b[k]);
                if (k <= top)
                {
                    bl += std::norm (a[k]);
                    br += std::norm (b[k]);
                    bx += (a[k] * std::conj (b[k])).real();
                }
            }
            const double bassShare = dbOf (bl + br) - dbOf (all);
            const double bassCorr = bx / std::sqrt (bl * br + 1.0e-30);
            const auto name = presets.getFactoryName (i);
            if (corr < worstCorr)
            {
                worstCorr = corr;
                worstCorrName = name;
            }
            if (mono < worstMono)
            {
                worstMono = mono;
                worstMonoName = name;
            }
            if (bassShare > -40.0 && bassCorr < worstBass)
            {
                worstBass = bassCorr;
                worstBassName = name;
            }
            juce::String problem;
            if (corr < 0.0)
                problem << "  L/R out of phase (correlation " << juce::String (corr, 2) << ")";
            if (mono < -4.5)
                problem << "  a mono sum loses " << juce::String (-mono, 1) << " dB";
            // The bass: in opposition (negative correlation), or losing more in a mono sum than voices panned in
            // phase do (the pan law: up to 3 dB). Panned voices lower the correlation without cancelling anything.
            const double bassMono = dbOf (bl + br + 2.0 * bx) - dbOf (2.0 * (bl + br));
            if (bassShare > -40.0 && (bassCorr < 0.0 || bassMono < -3.0))
                problem << "  the bass loses " << juce::String (-bassMono, 1) << " dB in mono (correlation " << juce::String (bassCorr, 2) << ")";
            if (bassShare > -40.0)
                worstBassMono = std::min (worstBassMono, bassMono);
            if (problem.isNotEmpty())
            {
                fail (name + ":" + problem);
                ++flagged;
            }
        }
        line ("   " + juce::String (presets.getNumFactoryPresets()) + " sounds: " + juce::String (flagged) + " with a phase problem");
        line ("   lowest L/R correlation " + juce::String (worstCorr, 2) + " (" + worstCorrName + "), largest mono loss " + juce::String (-worstMono, 1)
              + " dB (" + worstMonoName + "), lowest bass correlation " + juce::String (worstBass, 3) + " (" + worstBassName + "), largest bass mono loss "
              + juce::String (-worstBassMono, 2) + " dB");
    }

    line ("== " + juce::String (failures) + " failure(s), " + juce::String (warnings) + " warning(s)");
    if (reportFile != juce::File())
        reportFile.replaceWithText (report.joinIntoString ("\n") + "\n");
    return failures;
}
