#include "SpatialEditor.h"

#include "../Parameters.h"
#include "Engine/SynthParams.h"
#include "Util/MidiValues.h"
#include "KnobArt.h"

#include <algorithm>
namespace augur5::spatial
{

namespace P = augur5::params;

namespace
{
// The LFO's wave choice as a set of waves (TRI 1, SAW 2, SQR 4, S&H 8): SAW, TRI and SQR combine, S&H stands alone.
constexpr int lfoMasks[8] { 1, 2, 4, 8, 3, 6, 5, 7 }; // TRI, SAW, SQR, S&H, SAW+TRI, SAW+SQR, TRI+SQR, SAW+TRI+SQR
constexpr int lfoButtonBits[4] { 2, 1, 4, 8 };        // the keys: SAW, TRI, SQR, S&H

int lfoSettingFor (int mask)
{
    for (int i = 0; i < 8; ++i)
        if (lfoMasks[i] == mask)
            return i;
    return 0;
}

// The theme is the process's: every open AUGUR-5 editor follows it.
std::vector<SpatialEditor*>& openEditors()
{
    static std::vector<SpatialEditor*> list;
    return list;
}

bool settingsLoaded = false;

void refreshLook (juce::LookAndFeel_V4& look)
{
    const auto& t = theme();
    look.setColour (juce::PopupMenu::backgroundColourId, t.slabTop);
    look.setColour (juce::PopupMenu::textColourId, t.ink);
    look.setColour (juce::PopupMenu::headerTextColourId, t.caption);
    look.setColour (juce::PopupMenu::highlightedBackgroundColourId, t.orange);
    look.setColour (juce::PopupMenu::highlightedTextColourId, onText (t.orange));
    look.setColour (juce::TooltipWindow::backgroundColourId, t.dark ? t.slabTop.brighter (0.15f) : juce::Colour (0xff20242c));
    look.setColour (juce::TooltipWindow::textColourId, t.dark ? t.ink : juce::Colours::white);
    look.setColour (juce::TooltipWindow::outlineColourId, juce::Colours::transparentBlack);
    look.setColour (juce::AlertWindow::backgroundColourId, t.slabTop);
    look.setColour (juce::AlertWindow::textColourId, t.ink);
    look.setColour (juce::AlertWindow::outlineColourId, t.slabEdge);
    look.setColour (juce::TextEditor::backgroundColourId, t.well);
    look.setColour (juce::TextEditor::textColourId, t.ink);
    look.setColour (juce::TextEditor::outlineColourId, t.wellEdge);
    look.setColour (juce::TextButton::buttonColourId, t.keyTop);
    look.setColour (juce::TextButton::textColourOffId, t.ink);
}

} // namespace

//==============================================================================
// Canvas

Canvas::Canvas (Augur5Processor& p)
    : proc (p), state (p.getParameters()), lfoWave (state, P::lfo_wave), lfoSync (state, P::lfo_sync), lfo2Wave (state, P::lfo2_wave),
      lfo2Sync (state, P::lfo2_sync), voiceCount (state, P::voice_count)
{
    fxLive.getOrder = [this] { return proc.getFxOrder(); };
    fxLive.setOrder = [this] (const std::array<int, 8>& o) { proc.setFxOrder (o); };
    fxLive.compGainReduction = [this] { return proc.getEngine().getCompGainReduction(); };
    fxLive.phaserHz = [this] { return proc.getEngine().getPhaserHz(); };
    fxLive.flangerMs = [this] { return proc.getEngine().getFlangerMs(); };
    fxLive.echoHeadMs = [this] { return proc.getEngine().getEchoHeadMs(); };
    fxLive.tempo = [this] { return proc.getEngine().getTempo(); };
    setSize (width, height);
    setOpaque (true);
    for (auto& page : pages)
    {
        page = std::make_unique<juce::Component>();
        page->setInterceptsMouseClicks (false, true);
        addChildComponent (*page);
        page->setBounds (getLocalBounds());
    }
    buildHeader();
    buildMain();
    buildMod();
    buildArp();
    buildVoice();
    buildFx();
    buildAugury();
    buildStrip();
    buildFooter();
    showTab (0);
    const auto logPath = juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_FRAMES", {});
    if (juce::File::isAbsolutePath (logPath))
    {
        frameLog = juce::File (logPath);
        // Measurement only: AUGUR_SPATIAL_TAB=<n> opens that page, so every page can be timed in a real window.
        const auto openTab = juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_TAB", {});
        if (openTab.containsOnly ("0123456789") && openTab.isNotEmpty())
            showTab (juce::jlimit (0, numTabs - 1, openTab.getIntValue()));
        // AUGUR_SPATIAL_FLY=1: the AUGURY page, the sound on the panel in all four corners, the bird circling (timing).
        if (juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_FLY", {}).isNotEmpty())
        {
            showTab (5);
            for (int c = 0; c < AuguryModel::numCorners; ++c)
                proc.getAugury().capture (c, "timing");
            flyClock = 0.0f;
        }
        // AUGUR_SPATIAL_FX=<n>: the FX page on that effect, switched on (its scene moving), to time the scenes.
        const auto openFx = juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_FX", {});
        if (openFx.containsOnly ("0123456789") && openFx.isNotEmpty())
        {
            const int fxId = juce::jlimit (0, fx::count - 1, openFx.getIntValue());
            showTab (4);
            showEffect (fxId);
            if (auto* on = state.getParameter (fx::onParam (fxId)))
                on->setValueNotifyingHost (1.0f);
        }
    }
}

Canvas::~Canvas()
{
    if (layoutRoot == this)
        layoutRoot = nullptr;
}

LedKnob* Canvas::knob (juce::Component& page, const juce::String& id, const juce::String& name, int d, int cx, int cy, juce::Colour c, bool bipolar,
                       float labelW)
{
    auto k = std::make_unique<LedKnob> (state, id, name, d, c, bipolar, labelW);
    auto* raw = k.get();
    page.addAndMakeVisible (*raw);
    raw->place (cx, cy);
    animated.push_back (raw);
    owned.push_back (std::move (k));
    return raw;
}

Key* Canvas::key (juce::Component& page, const juce::String& id, const juce::String& text, int x, int y, int w, juce::Colour c, int h)
{
    auto* k = add (page, std::make_unique<Key> (text, c), { x - 1, y - 1, w + 2, h + 2 });
    if (id.isNotEmpty())
        k->bind (state, id);
    return k;
}

Key* Canvas::waveKey (juce::Component& page, const juce::String& id, Key::Icon icon, int x, int y, juce::Colour c, int w, int h)
{
    auto* k = add (page, std::make_unique<Key> ("wave", c, icon, false), { x - 2, y - 2, w + 4, h + 4 });
    if (id.isNotEmpty())
        k->bind (state, id);
    return k;
}

KeyGroup* Canvas::group (juce::Component& page, const juce::String& id, juce::StringArray items, int x, int y, int itemW, int gap, juce::Colour c, int h)
{
    const int n = items.size();
    auto* g = add (page, std::make_unique<KeyGroup> (std::move (items), c, itemW, gap), { x, y, n * itemW + (n - 1) * gap, h });
    if (id.isNotEmpty())
        g->bind (state, id);
    return g;
}

Choice* Canvas::choice (juce::Component& page, const juce::String& id, int x, int y, int w, juce::Colour c)
{
    return add (page, std::make_unique<Choice> (state, id, c), { x, y, w, 28 });
}

void Canvas::buildHeader()
{
    add (*this, std::make_unique<PresetScreen> (proc.getPresets(), [this] { openPresets(); }), { 500, 28, 280, 44 });
    tabs = add (*this, std::make_unique<TabBar> (juce::StringArray { "MAIN", "MOD", "ARP", "VOICE", "FX", "AUGURY" }), { 786, 32, 352, 36 });
    tabs->onChange = [this] (int i) { showTab (i); };
    auto* undo = add (*this,
                      std::make_unique<IconButton> (std::vector<juce::Path> { juce::Drawable::parseSVGPath ("M5 7 H12 A4 4 0 0 1 12 15 H7"),
                                                                              juce::Drawable::parseSVGPath ("M7 4 L4 7 L7 10") },
                                                    "Undo"),
                      { 1142, 36, 30, 28 });
    undo->onClick = [this] { proc.undo(); };
    auto* redo = add (*this,
                      std::make_unique<IconButton> (std::vector<juce::Path> { juce::Drawable::parseSVGPath ("M13 7 H6 A4 4 0 0 0 6 15 H11"),
                                                                              juce::Drawable::parseSVGPath ("M11 4 L14 7 L11 10") },
                                                    "Redo"),
                      { 1172, 36, 30, 28 });
    redo->onClick = [this] { proc.redo(); };
    juce::Path ring;
    ring.addEllipse (5.0f, 5.0f, 8.0f, 8.0f);
    auto* settings = add (*this,
                          std::make_unique<IconButton> (
                              std::vector<juce::Path> { ring, juce::Drawable::parseSVGPath (
                                                                  "M9 1 V4 M9 14 V17 M1 9 H4 M14 9 H17 M3.3 3.3 L5.4 5.4 M12.6 12.6 L14.7 14.7 M3.3 14.7 L5.4 12.6 M12.6 5.4 L14.7 3.3") },
                              "Settings: size, theme, motion, save"),
                          { 1202, 36, 30, 28 });
    settings->onClick = [this] { openSettings(); };
}

void Canvas::buildMain()
{
    auto& page = *pages[0];
    const auto& t = theme();
    const auto orange = t.orange, cobalt = t.cobalt, teal = t.teal, violet = t.violet, amber = t.amber;

    // ============================================================ oscillators
    // Each oscillator on one grid: wave keys in the title row, the big FREQUENCY on the left, FINE over PULSE WIDTH on
    // the right, switches and the octave along the bottom. The octave names itself.
    waveKey (page, P::osc1_saw, Key::Icon::saw, 230, 168, orange);
    waveKey (page, P::osc1_pulse, Key::Icon::pulse, 270, 168, orange);
    knob (page, P::osc1_freq, "FREQUENCY", 58, 130, 250, orange, true);
    knob (page, P::osc1_fine, "FINE", 34, 264, 228, orange, true);
    knob (page, P::osc1_pw, "PULSE WIDTH", 34, 264, 306, orange, false, 76.0f);
    key (page, P::osc1_sync, "SYNC", 84, 362, 92, orange);
    choice (page, P::osc1_oct, 227, 362, 74, orange)->prefix = "OCT";

    waveKey (page, P::osc2_saw, Key::Icon::saw, 452, 168, cobalt);
    waveKey (page, P::osc2_tri, Key::Icon::triangle, 492, 168, cobalt);
    waveKey (page, P::osc2_pulse, Key::Icon::pulse, 532, 168, cobalt);
    knob (page, P::osc2_freq, "FREQUENCY", 58, 392, 250, cobalt, true);
    knob (page, P::osc2_fine, "FINE", 34, 526, 228, cobalt, true);
    knob (page, P::osc2_pw, "PULSE WIDTH", 34, 526, 306, cobalt, false, 76.0f);
    key (page, P::osc2_lofreq, "LO FREQ", 342, 362, 84, cobalt);
    key (page, P::osc2_kbd, "KBD", 430, 362, 54, cobalt);
    choice (page, P::osc2_oct, 489, 362, 74, cobalt)->prefix = "OCT";

    // ============================================================ mixer
    knob (page, P::mix_osc1, "OSC A", 40, 650, 198, orange);
    knob (page, P::mix_osc2, "OSC B", 40, 728, 198, cobalt);
    knob (page, P::mix_noise, "NOISE", 40, 650, 298, t.grey);
    knob (page, P::mix_drive, "DRIVE", 40, 728, 298, amber);

    // ============================================================ filter
    knob (page, P::flt_cutoff, "CUTOFF", 64, 852, 208, orange);
    knob (page, P::flt_reso, "RESONANCE", 42, 962, 194, orange, false, 84.0f);
    knob (page, P::flt_env_amt, "ENV AMOUNT", 42, 1062, 194, orange, true, 96.0f);
    group (page, P::flt_keytrack, { "OFF", "HALF", "FULL" }, 802, 302, 48, 4, orange);
    choice (page, P::flt_model, 966, 302, 144, orange);
    add (page, std::make_unique<FilterScreen> (state, live), { 802, 342, 308, 62 });

    // ============================================================ voices
    add (page, std::make_unique<VoiceCounter> (state, P::voice_count), { 1154, 160, 84, 56 });
    key (page, P::unison, "UNISON", 1254, 166, 100, orange);
    key (page, P::legato, "LEGATO", 1366, 166, 100, orange);
    knob (page, P::glide, "GLIDE", 40, 1182, 270, cobalt);
    knob (page, P::master_tune, "TUNE", 40, 1258, 270, cobalt, true);
    knob (page, P::voice_detune, "DETUNE", 40, 1334, 270, cobalt, false, 72.0f);
    knob (page, P::analog_age, "ANALOG AGE", 40, 1420, 270, amber, false, 94.0f);
    add (page, std::make_unique<VoiceMeters> (live), { 1154, 330, 314, 72 });

    // ============================================================ poly mod
    key (page, P::pm_on, "ON", 206, 440, 60, orange);
    knob (page, P::pm_fenv_amt, "FILTER ENV", 44, 112, 530, orange, false, 92.0f);
    knob (page, P::pm_osc2_amt, "OSC B", 44, 222, 530, cobalt);
    for (auto* k : { key (page, P::pm_dst_freqa, "FREQ A", 68, 616, 62, orange), key (page, P::pm_dst_pwa, "PW A", 136, 616, 62, orange),
                     key (page, P::pm_dst_filter, "FILTER", 204, 616, 62, orange) })
        k->ledPlace = Key::LedPlace::top;

    // ============================================================ LFO and wheel-mod
    {
        // SAW, TRI and SQR combine (as on the classic poly): a key adds or removes its wave; S&H stands alone.
        const Key::Icon icons[4] { Key::Icon::saw, Key::Icon::triangle, Key::Icon::square, Key::Icon::sampleHold };
        const char* tips[4] { "LFO saw (combines with triangle and square)", "LFO triangle (combines with saw and square)",
                              "LFO square (combines with saw and triangle)", "LFO sample and hold" };
        for (int i = 0; i < 4; ++i)
        {
            auto* k = waveKey (page, {}, icons[i], 310 + 42 * i, 472, teal, 38, 28);
            k->setComponentID (P::lfo_wave); // (the IDs view and the checks find the parameter the key sets)
            const int bit = lfoButtonBits[i];
            k->setTooltip (tips[i]);
            k->follow = [this, bit] { return (lfoMasks[juce::jlimit (0, 7, lfoWave.index())] & bit) != 0; };
            k->onChange = [this, bit] (bool) {
                const int mask = lfoMasks[juce::jlimit (0, 7, lfoWave.index())];
                int next = bit;
                if (bit != 8 && mask != 8)
                    next = (mask ^ bit) == 0 ? mask : (mask ^ bit); // the last wave stays on
                lfoWave.setIndex (lfoSettingFor (next));
            };
        }
    }
    auto* rate = knob (page, P::lfo_rate, "RATE", 52, 352, 560, teal);
    rate->dimmed = [this] { return lfoSync.index() == 1; }; // synced: the NOTE sets the rate
    knob (page, P::lfo_amount, "MATRIX AMT", 36, 446, 548, teal, false, 80.0f);
    knob (page, P::lfo_delay, "DELAY", 36, 446, 640, teal);
    key (page, P::lfo_sync, "SYNC", 310, 652, 84, teal);
    choice (page, P::lfo_div, 310, 688, 84, teal)->dimmed = [this] { return lfoSync.index() == 0; };
    knob (page, P::wm_mix, "SOURCE MIX", 34, 540, 528, teal, false, 72.0f);
    knob (page, P::wm_amount, "INITIAL", 34, 614, 528, teal, false, 64.0f);
    {
        const char* ids[5] { P::wm_freq_a, P::wm_freq_b, P::wm_pw_a, P::wm_pw_b, P::wm_filter };
        const char* labels[5] { "FREQ A", "FREQ B", "PW A", "PW B", "FILTER" };
        for (int k = 0; k < 5; ++k)
            key (page, ids[k], labels[k], 506, 578 + 30 * k, 132, teal);
    }

    // ============================================================ envelopes
    {
        const std::array<std::array<juce::String, 4>, 2> ids { { { P::fenv_a, P::fenv_d, P::fenv_s, P::fenv_r }, { P::aenv_a, P::aenv_d, P::aenv_s, P::aenv_r } } };
        const char* labels[4] { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
        for (int e = 0; e < 2; ++e)
        {
            const int x0 = e == 0 ? 692 : 962;
            const auto colour = e == 0 ? orange : cobalt;
            for (int k = 0; k < 4; ++k)
                knob (page, ids[static_cast<size_t> (e)][static_cast<size_t> (k)], labels[k], 32,
                      juce::roundToInt (static_cast<float> (x0) + 42.75f + 57.5f * static_cast<float> (k)), 652, colour, false, 56.0f);
            add (page, std::make_unique<EnvelopeScreen> (state, ids[static_cast<size_t> (e)], colour, e == 0 ? "FILTER" : "AMP", live),
                 { x0 + 14, 506, 230, 94 });
        }
    }

    // ============================================================ amplifier
    // LEVEL on the left; then a 2 x 3 grid: what playing does (velocity, pressure) and where it sits (spread, pan, and
    // the stereo mode as a key on the same row and label line as AFTERTOUCH).
    add (page, std::make_unique<Fader3D> (state, P::amp_level, "LEVEL", orange), { 1262, 474, 56, 258 });
    knob (page, P::amp_velocity, juce::String::fromUTF8 ("VEL \xe2\x80\xba AMP"), 36, 1360, 512, orange, false, 80.0f);
    knob (page, P::flt_velocity, juce::String::fromUTF8 ("VEL \xe2\x80\xba FILTER"), 36, 1360, 598, orange, false, 80.0f);
    knob (page, P::at_amount, "AFTERTOUCH", 36, 1360, 684, violet, false, 80.0f);
    knob (page, P::voice_spread, "SPREAD", 36, 1434, 512, cobalt, false, 72.0f);
    knob (page, P::voice_pan, "PAN", 36, 1434, 598, cobalt, true, 72.0f);
    key (page, P::spread_mode, "BY VOICE", 1397, 670, 74, cobalt)->setTooltip ("Spread Mode: off keeps the image centred, on spreads the voices");
}

void Canvas::buildMod()
{
    auto& page = *pages[1];
    const auto& t = theme();

    // ============================================================ matrix: SOURCE -> DESTINATION, AMOUNT
    for (int slot = 1; slot <= P::kNumMatrixSlots; ++slot)
    {
        const int y = 182 + 38 * (slot - 1);
        choice (page, P::mmSrc (slot), 96, y, 220, t.orange);
        choice (page, P::mmDst (slot), 352, y, 220, t.cobalt);
        auto* amount = add (page, std::make_unique<AmountBar> (state, P::mmAmt (slot)), { 590, y, 306, 28 });
        ParamLink src (state, P::mmSrc (slot)), dst (state, P::mmDst (slot));
        // The engine's own rule: one LFO for all voices, so its rate follows only the global sources.
        amount->active = [src, dst] {
            return augur::isMatrixRouteActive (static_cast<augur::ModSource> (src.index()), static_cast<augur::ModDest> (dst.index()));
        };
        amount->inactiveReason = "LFO RATE follows only MOD WHEEL and AFTERTOUCH (one LFO for all voices).";
    }

    // ============================================================ LFO 2: wave keys, rate or note, the screen
    {
        const Key::Icon icons[7] { Key::Icon::sine, Key::Icon::triangle, Key::Icon::saw, Key::Icon::sawDown, Key::Icon::square, Key::Icon::sampleHold,
                                   Key::Icon::smooth };
        const char* tips[7] { "LFO 2 sine", "LFO 2 triangle", "LFO 2 saw up", "LFO 2 saw down", "LFO 2 square", "LFO 2 sample and hold",
                              "LFO 2 smooth random" };
        for (int i = 0; i < 7; ++i)
        {
            auto* k = waveKey (page, {}, icons[i], 940 + 38 * i, 160, t.teal, 34, 26);
            k->setComponentID (P::lfo2_wave);
            k->setTooltip (tips[i]);
            k->follow = [this, i] { return lfo2Wave.index() == i; };
            k->onChange = [this, i] (bool) { lfo2Wave.setIndex (i); }; // one of seven: a lit key stays lit
        }
    }
    auto* rate2 = knob (page, P::lfo2_rate, "RATE", 44, 980, 238, t.teal);
    rate2->dimmed = [this] { return lfo2Sync.index() == 1; };
    key (page, P::lfo2_sync, "SYNC", 1040, 204, 76, t.teal);
    key (page, P::lfo2_retrig, "RETRIG", 1124, 204, 80, t.teal)->setTooltip ("LFO 2 Retrigger: on, every note starts the wave; off, all voices share one");
    choice (page, P::lfo2_div, 1040, 246, 164, t.teal)->dimmed = [this] { return lfo2Sync.index() == 0; };
    add (page, std::make_unique<LfoScreen> (state, live), { 1222, 158, 246, 130 });

    // ============================================================ mod envelope
    add (page, std::make_unique<EnvelopeScreen> (state, std::array<juce::String, 4> { P::menv_a, P::menv_d, P::menv_s, P::menv_r }, t.violet, "MOD", live),
         { 940, 360, 236, 124 });
    {
        const char* ids[4] { P::menv_a, P::menv_d, P::menv_s, P::menv_r };
        const char* labels[4] { "ATTACK", "DECAY", "SUSTAIN", "RELEASE" };
        for (int k = 0; k < 4; ++k)
            knob (page, ids[k], labels[k], 32, 1234 + 62 * k, 412, t.violet, false, 58.0f);
    }

    // ============================================================ routing map
    add (page, std::make_unique<MatrixScreen> (state), { 68, 556, 1400, 178 });
}

void Canvas::buildArp()
{
    auto& page = *pages[2];
    const auto& t = theme();
    key (page, P::arp_on, "ARP", 68, 160, 80, t.orange);
    key (page, P::arp_latch, "LATCH", 156, 160, 90, t.orange);
    group (page, P::arp_mode, { "UP", "DOWN", "UP-DOWN", "RANDOM", "ORDER" }, 68, 218, 92, 4, t.orange);
    choice (page, P::arp_rate, 68, 278, 120, t.orange);
    group (page, P::arp_oct, { "1", "2", "3", "4" }, 204, 278, 44, 4, t.orange);
    knob (page, P::arp_gate, "GATE", 48, 600, 200, t.orange);
    knob (page, P::arp_swing, "SWING", 48, 688, 200, t.orange);
    add (page, std::make_unique<ArpScreen> (state, live), { 780, 160, 688, 240 });

    keyboard = add (page, std::make_unique<PianoKeys> (live, [this] (int note, float vel, bool on) {
                        proc.sendUiMidi (on ? 0x90 : 0x80, note, on ? juce::jlimit (1, 127, juce::roundToInt (vel * 127.0f)) : 0);
                    }),
                    { 72, 482, 1392, 248 });
    add (page, std::make_unique<OctaveScreen> (*keyboard), { 1306, 440, 162, 28 });
}

void Canvas::buildVoice()
{
    auto& page = *pages[3];
    const auto& t = theme();

    // ============================================================ oscillator extras
    knob (page, P::mix_sub, "SUB", 48, 140, 208, t.orange);
    knob (page, P::mix_ring, "RING MOD", 48, 287, 208, t.cobalt);
    knob (page, P::osc_xmod, juce::String::fromUTF8 ("FM B \xe2\x80\xba A"), 48, 434, 208, t.violet);
    group (page, P::sub_oct, { "-1 OCT", "-2 OCT" }, 68, 296, 80, 4, t.orange);

    // ============================================================ filter extras
    group (page, P::flt_slope, { "24 dB", "12 dB" }, 550, 174, 70, 4, t.orange);
    group (page, P::flt_mode, { "LP", "BP", "HP" }, 712, 174, 52, 4, t.orange);
    knob (page, P::hpf_cutoff, "HPF", 44, 944, 196, t.orange);
    add (page, std::make_unique<FilterScreen> (state, live), { 550, 256, 438, 144 });

    // ============================================================ engine
    group (page, P::osc_model, { "REV 3  (CEM3340)", "REV 1  (SSM2030)" }, 1032, 174, 215, 4, t.cobalt);
    group (page, P::quality, { "ECO", "GREAT", "DIVINE" }, 1032, 230, 142, 4, t.cobalt);
    key (page, P::offline_quality, "RENDER OFFLINE IN DIVINE", 1032, 270, 434, t.cobalt)
        ->setTooltip ("While the host renders offline, the engine runs at DIVINE (4x) whatever the quality above");
    group (page, P::voice_mode, { "POLY", "DUO" }, 1032, 330, 87, 4, t.cobalt);
    choice (page, P::pb_range, 1222, 330, 112, t.cobalt);
    choice (page, P::pb_down, 1346, 330, 120, t.cobalt);
    key (page, P::vintage_cv, "VINTAGE 7-BIT KNOBS", 1032, 370, 434, t.amber)
        ->setTooltip ("Knobs read in 128 steps, as the Rev 3's digitised pots");

    // ============================================================ voice calibration: a card per voice
    for (int v = 1; v <= P::kNumTrims; ++v)
    {
        const int x0 = 68 + (v - 1) * 176;
        const int index = v - 1;
        add (page, std::make_unique<Led> ("VOICE " + juce::String (v), t.cobalt, [this, index] { return std::sqrt (proc.getVoiceLevel (index)); }),
             { x0 + 40, 482, 86, 28 });
        knob (page, P::trimTune (v), "TUNE", 44, x0 + 83, 560, t.cobalt, true);
        knob (page, P::trimCut (v), "CUTOFF", 44, x0 + 83, 656, t.orange, true);
    }
}

void Canvas::buildFx()
{
    auto& page = *pages[4];

    // ============================================================ the chain
    fxRack = add (page, std::make_unique<FxRack> (state, fxLive), { 68, 160, 1400, 92 });
    for (int id = 0; id < fx::count; ++id)
        key (fxRack->slot (id), fx::onParam (id), "ON", 10, 54, 62, fx::accent (id), 26);

    // ============================================================ one editor per effect (the selected one shows)
    for (int id = 0; id < fx::count; ++id)
    {
        auto* box = add (page, std::make_unique<juce::Component>(), getLocalBounds());
        box->setInterceptsMouseClicks (false, true);
        fxEditors[static_cast<size_t> (id)] = box;
        const auto& sp = fx::spec (id);
        const auto c = fx::accent (id);
        key (*box, fx::onParam (id), "ON", 1380, 290, 88, c, 26)->setTooltip (juce::String (fx::title (id)) + " on or off");
        int y = 380;
        for (const auto& row : sp.choices)
        {
            const auto labels = row.labels();
            group (*box, row.id, labels, 176, y, labels.size() > 8 ? 44 : 92, 4, c);
            y += 40;
        }
        // Knobs: up to six in a row, a second row when there are more.
        const int count = static_cast<int> (sp.knobs.size());
        const int perRow = count > 6 ? (count + 1) / 2 : juce::jmax (1, count);
        const int cell = juce::jmin (124, 880 / perRow);
        const int knobTop = y + 8;
        for (int i = 0; i < count; ++i)
        {
            const auto& k = sp.knobs[static_cast<size_t> (i)];
            const bool bipolar = std::any_of (sp.bipolar.begin(), sp.bipolar.end(), [&k] (const char* b) { return juce::String (b) == k.id; });
            knob (*box, k.id, k.label, 48, 68 + cell * (i % perRow) + cell / 2, knobTop + 40 + 104 * (i / perRow), c, bipolar, 110.0f);
        }
        const int rows = (count + perRow - 1) / perRow;
        const int ky = knobTop + rows * 104 + 8;
        int x = 68;
        for (const auto& k : sp.keys)
        {
            key (*box, k.id, k.label, x, ky, 132, c);
            x += 144;
        }
        for (const auto& k : sp.screens)
        {
            choice (*box, k.id, x, ky, 168, c)->prefix = k.label;
            x += 180;
        }
    }
    fxScreen = add (page, std::make_unique<FxScreen> (state, fxLive), { 968, 324, 500, 408 });
    fxRack->onSelect = [this] (int id) { selectFx (id); };
    selectFx (fxRack->getSelected());
}

void Canvas::selectFx (int id)
{
    for (int i = 0; i < fx::count; ++i)
        fxEditors[static_cast<size_t> (i)]->setVisible (i == id);
    if (fxScreen != nullptr)
        fxScreen->setEffect (id);
    background = {}; // the section's title and notes are the selected effect's
    repaint();
}

void Canvas::showEffect (int id)
{
    if (fxRack != nullptr)
        fxRack->select (id);
}

void Canvas::buildAugury()
{
    auto& page = *pages[5];
    auto& augury = proc.getAugury();
    const auto& t = theme();
    add (page, std::make_unique<MorphField> (augury), { 68, 160, 728, 572 });

    // ============================================================ corners
    const juce::Colour colours[AuguryModel::numCorners] { t.orange, t.cobalt, t.teal, t.violet };
    const auto action = [this, &page] (const juce::String& text, int x, int y, int w, juce::Colour c, const juce::String& tip, std::function<void()> fn) {
        auto* k = key (page, {}, text, x, y, w, c);
        k->toggles = false; // an action, not a state
        k->ledPlace = Key::LedPlace::none;
        k->setTooltip (tip);
        k->onClick = std::move (fn);
        return k;
    };
    for (int c = 0; c < AuguryModel::numCorners; ++c)
    {
        const int y = 160 + 60 * c;
        auto* name = add (page, std::make_unique<CornerName> (augury, c), { 852, y + 4, 300, 40 });
        action ("CAPTURE", 1168, y + 10, 96, colours[c], "Keep the sound on the panel in this corner",
                [this, c] { proc.getAugury().capture (c, proc.getPresets().getCurrentName()); });
        auto* recall = action ("RECALL", 1272, y + 10, 88, colours[c], "Play this corner's sound exactly", [this, c] { proc.getAugury().recall (c); });
        auto* clear = action ("CLEAR", 1368, y + 10, 88, t.grey, "Empty this corner", [this, c] { proc.getAugury().clear (c); });
        name->needsSound = { recall, clear };
    }

    // ============================================================ omen
    omenAmount = add (page, std::make_unique<OmenAmount>(), { 840, 546, 440, 28 });
    for (int gi = 0; gi < AuguryModel::numGroups; ++gi)
    {
        auto* k = key (page, {}, AuguryModel::groupName (gi), 840 + (gi % 3) * 212, 604 + (gi / 3) * 36, 200, t.cobalt);
        k->setTooltip ("A locked group keeps its settings when the omen is cast");
        omenLocks[static_cast<size_t> (gi)] = k;
    }
    action ("CAST THE OMEN", 840, 690, 300, t.orange, "A new variation of the sound on the panel (UNDO goes back)", [this] {
        juce::uint32 locked = 0;
        for (int gi = 0; gi < AuguryModel::numGroups; ++gi)
            if (omenLocks[static_cast<size_t> (gi)]->isOn())
                locked |= 1u << gi;
        proc.getAugury().castOmen (omenAmount->getValue(), locked);
    })->setSize (302, 38);
    add (page, std::make_unique<OmenNumber> (augury), { 1160, 690, 308, 36 });
}

void Canvas::buildPanels (PresetPanel::Actions presetActions, SettingsPanel::Actions settingsActions)
{
    presetPanel = std::make_unique<PresetPanel> (proc.getPresets(), std::move (presetActions));
    settingsPanel = std::make_unique<SettingsPanel> (state, std::move (settingsActions));
    for (auto* p : { static_cast<Panel*> (presetPanel.get()), static_cast<Panel*> (settingsPanel.get()) })
    {
        addChildComponent (*p);
        p->setBounds (getLocalBounds());
    }
}

void Canvas::openPresets (const juce::String& category)
{
    if (presetPanel != nullptr)
        presetPanel->openOn (*this, category);
}

void Canvas::openSettings()
{
    if (settingsPanel != nullptr)
        settingsPanel->open (*this);
}

void Canvas::closePanels()
{
    for (auto* p : { static_cast<Panel*> (presetPanel.get()), static_cast<Panel*> (settingsPanel.get()) })
        if (p != nullptr && p->isVisible())
            p->close();
}

Panel* Canvas::openPanel() const
{
    if (presetPanel != nullptr && presetPanel->isVisible())
        return presetPanel.get();
    if (settingsPanel != nullptr && settingsPanel->isVisible())
        return settingsPanel.get();
    return nullptr;
}

void Canvas::buildStrip()
{
    const auto& t = theme();
    add (*this,
         std::make_unique<Wheel3D> (
             true, t.orange, [this] { return proc.getBendShown(); },
             [this] (float v) {
                 const int value = augur::pitchBendToMidi (v);
                 proc.sendUiMidi (0xE0, value & 127, value >> 7);
             }),
         { 80, 798, 26, 117 });
    add (*this,
         std::make_unique<Wheel3D> (
             false, t.cobalt, [this] { return proc.getModWheelShown(); },
             [this] (float v) { proc.sendUiMidi (0xB0, 1, juce::jlimit (0, 127, juce::roundToInt (v * 127.0f))); }),
         { 132, 798, 26, 117 });
    add (*this, std::make_unique<Led> ("BEND", t.orange, [this] { return std::abs (proc.getBendShown()); }), { 196, 813, 48, 28 });
    add (*this, std::make_unique<Led> ("MOD", t.cobalt, [this] { return proc.getModWheelShown(); }), { 262, 813, 48, 28 });
    add (*this, std::make_unique<Led> ("AT", t.violet, [this] { return proc.getPressureShown(); }), { 196, 863, 48, 28 });
    add (*this, std::make_unique<Led> ("GATE", t.teal, [this] { return proc.isGateShown() ? 1.0f : 0.0f; }), { 262, 863, 48, 28 });
    add (*this, std::make_unique<HorizonScreen> (proc.getAudioTap(), [this] { return proc.getSampleRate(); }), { 388, 778, 760, 182 });
    knob (*this, P::master_volume, "MASTER", 44, 1212, 846, t.orange);
    const char* cats[6] { "BASS", "LEAD", "PAD", "PLUCK", "KEYS", "ARP" };
    const char* names[6] { "Bass", "Lead", "Pad", "Pluck", "Keys", "Arp" };
    for (int i = 0; i < 6; ++i)
    {
        auto* k = key (*this, {}, cats[i], 1262 + 62 * (i % 2), 800 + 38 * (i / 2), 56, i % 2 == 0 ? t.orange : t.cobalt);
        k->toggles = false; // a browse action, not a state: no light
        k->ledPlace = Key::LedPlace::none;
        k->setTooltip (juce::String ("Browse the ") + names[i] + " sounds");
        const juce::String category (names[i]);
        k->onClick = [this, category] { openPresets (category); };
    }
}

void Canvas::buildFooter()
{
    const auto& t = theme();
    themeGroup = group (*this, {}, { "WHITE", "DARK", "NEON" }, 1308, 993, 56, 4, t.orange, 26);
    themeGroup->fontPx = 8.5f;
    themeGroup->setSelected (static_cast<int> (themeId()));
    themeGroup->onChange = [this] (int i) {
        if (onTheme)
            onTheme (static_cast<ThemeId> (i));
    };
    motionKey = key (*this, {}, "REDUCE MOTION", 1150, 993, 146, t.cobalt, 26);
    motionKey->fontPx = 8.5f;
    motionKey->setOn (reducedMotion);
    motionKey->setTooltip ("Gentler motion: controls settle at once, the sea slows down");
    motionKey->onChange = [this] (bool on) {
        if (onReducedMotion)
            onReducedMotion (on);
    };
}

void Canvas::showTab (int index)
{
    index = juce::jlimit (0, numTabs - 1, index);
    tab = index;
    for (int i = 0; i < numTabs; ++i)
        pages[static_cast<size_t> (i)]->setVisible (i == index);
    if (tabs != nullptr)
        tabs->setSelected (index);
    background = {};
    repaint();
}

void Canvas::themeChanged()
{
    background = {};
    if (themeGroup != nullptr)
        themeGroup->setSelected (static_cast<int> (themeId()));
    if (motionKey != nullptr)
        motionKey->setOn (reducedMotion);
    // Colours are read from the theme when painting, but accents chosen at build time are kept per control: the
    // section colours of each theme play the same roles, so a rebuild is not needed. Everything repaints.
    std::function<void (juce::Component&)> repaintAll = [&] (juce::Component& c) {
        c.repaint();
        for (auto* child : c.getChildren())
            repaintAll (*child);
    };
    repaintAll (*this);
    if (auto* p = openPanel())
        p->refreshBackdrop(); // the instrument behind the panel, in the new theme
}

void Canvas::tick (float dt)
{
    if (flyClock >= 0.0f) // measurement only: the bird circles the field, as a hand flying it would
    {
        flyClock += dt;
        auto& augury = proc.getAugury();
        augury.beginMorph();
        augury.setPosition ({ 0.5f + 0.38f * std::cos (flyClock * 0.9f), 0.5f + 0.38f * std::sin (flyClock * 0.9f) });
        augury.endMorph();
    }
    // While a panel is open the instrument is out of sight: only the panel moves.
    if (auto* p = openPanel())
    {
        p->animate (dt);
        return;
    }
    // What the instrument does, once per frame.
    live.voiceCount = juce::jlimit (1, LiveState::maxVoices, juce::roundToInt (voiceCount.value()));
    for (int v = 0; v < LiveState::maxVoices; ++v)
    {
        live.voiceLevel[static_cast<size_t> (v)] = proc.getVoiceLevel (v);
        live.voiceNote[static_cast<size_t> (v)] = proc.getVoiceNote (v);
    }
    live.gate = proc.isGateShown();
    int held = 0;
    for (int n = 0; n < 128; ++n)
    {
        live.held[static_cast<size_t> (n)] = proc.isKeyHeld (n);
        held += live.held[static_cast<size_t> (n)] ? 1 : 0;
    }
    const auto& engine = proc.getEngine();
    const auto arp = engine.getArpStep();
    live.arpCount = arp.count;
    live.arpNote = arp.note;
    live.lfo2Phase = engine.getLfo2Phase();
    live.tempo = engine.getTempo();
    if (held > lastHeld)
        ++live.noteOns;
    lastHeld = held;

    for (auto* a : animated)
        a->animate (dt);
}

void Canvas::paint (juce::Graphics& g)
{
    if (frameLog != juce::File())
        frameStart = juce::Time::getHighResolutionTicks();
    LayoutScope scope (this, "panel");
    background.draw (g, {}, width, height, [this] (juce::Graphics& cg) { paintBackground (cg); });
}

void Canvas::paintOverChildren (juce::Graphics& g)
{
    if (showParameterIds && openPanel() == nullptr)
        paintParameterIds (g);
    if (frameLog == juce::File() || frameStart == 0)
        return;
    const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - frameStart) * 1000.0;
    frameStart = 0;
    frameSum += ms;
    frameWorst = juce::jmax (frameWorst, ms);
    if (++frameCount < 150)
        return;
    frameLog.appendText (juce::String (frameCount) + " frames at " + juce::String (g.getInternalContext().getPhysicalPixelScaleFactor(), 2) + "x, "
                         + themeName (themeId ()) + ", tab " + juce::String (tab) + ": mean " + juce::String (frameSum / frameCount, 3) + " ms, worst "
                         + juce::String (frameWorst, 3) + " ms\n");
    frameSum = frameWorst = 0.0;
    frameCount = 0;
}

// Each visible control's parameter ID on a tag at its top left, over everything (controls that share a parameter, as
// the keys of one choice do, show it once). Drawn only while SHOW PARAMETER IDS is on.
void Canvas::paintParameterIds (juce::Graphics& g)
{
    const auto& t = theme();
    const auto font = Fonts::mono (9.0f);
    juce::StringArray shown;
    std::vector<juce::Rectangle<float>> placed; // a tag that would cover another one moves down below it
    std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (! child->isVisible())
                continue;
            const auto id = child->getComponentID();
            if (id.isNotEmpty() && state.getParameter (id) != nullptr && ! shown.contains (id))
            {
                shown.add (id);
                const auto at = getLocalArea (child, child->getLocalBounds()).toFloat();
                const float w = juce::GlyphArrangement::getStringWidth (font, id) + 8.0f;
                juce::Rectangle<float> tag (at.getX(), at.getY() - 2.0f, w, 13.0f);
                for (int tries = 0; tries < 6; ++tries)
                {
                    const auto hit = std::find_if (placed.begin(), placed.end(), [&tag] (const auto& r) { return r.intersects (tag); });
                    if (hit == placed.end())
                        break;
                    tag.setY (hit->getBottom() + 1.0f);
                }
                placed.push_back (tag);
                g.setColour (t.dark ? juce::Colour (0xf0101218) : juce::Colour (0xf020242c));
                g.fillRoundedRectangle (tag, 3.0f);
                g.setColour (juce::Colours::white);
                g.setFont (font);
                g.drawText (id, tag, juce::Justification::centred, false);
            }
            walk (*child);
        }
    };
    walk (*this);
}

void Canvas::paintBackground (juce::Graphics& g)
{
    const auto& t = theme();
    const float w = static_cast<float> (width), h = static_cast<float> (height);
    g.setGradientFill (juce::ColourGradient (t.deskTop, 0.0f, 0.0f, t.deskBottom, 0.0f, h, false));
    g.fillAll();
    // A broad light over the instrument, and a fine dot grid in the desk.
    g.setGradientFill (juce::ColourGradient (t.deskGlow.withAlpha (t.dark ? 0.35f : 0.8f), w * 0.5f, h * 0.18f, t.deskGlow.withAlpha (0.0f), w * 0.5f,
                                             h * 0.95f, true));
    g.fillAll();
    if (t.neon)
    {
        // NEON: a second, cold light from the lower right.
        g.setGradientFill (juce::ColourGradient (t.deskGlow2.withAlpha (0.4f), w * 0.85f, h * 0.9f, t.deskGlow2.withAlpha (0.0f), w * 0.4f, h * 0.4f, true));
        g.fillAll();
    }
    g.setColour ((t.dark ? juce::Colours::white : t.shadow).withAlpha (t.dark ? 0.035f : 0.045f));
    for (float y = 8.0f; y < h; y += 12.0f)
        for (float x = 8.0f; x < w; x += 12.0f)
            g.fillRect (x, y, 1.0f, 1.0f);
    // The instrument's case: the header on the back rail, whose edge (with the orange light the header's rule had) steps
    // down to the panel; the panel steps down to the strip's deck. The cheeks go on last, over everything.
    drawCaseStep (g);

    // Header.
    drawAugurLogo (g, 52.0f, 22.0f);
    drawCaption (g, "PRESET", { 500.0f, 77.0f, 280.0f, 11.0f }, juce::Justification::centred);
    g.setColour (t.slabEdge);
    g.fillRect (1262.0f, 32.0f, 1.0f, 40.0f);
    drawBrand (g, { 1276.0f, 24.0f, 208.0f, 52.0f }, false, juce::RectanglePlacement::xRight | juce::RectanglePlacement::yMid);

    // The open page's sections stand on the panel: their shadows end at its front edge (restored for the strip).
    g.saveState();
    g.reduceClipRegion (0, 0, width, juce::roundToInt (knobart::stepRow));
    if (tab == 0)
    {
        drawSlab (g, { 52, 116, 540, 299 }, "OSCILLATORS", t.orange);
        drawWell (g, { 68, 160, 246, 240 }, 11.0f, "OSC A", t.orange);
        drawWell (g, { 330, 160, 246, 240 }, 11.0f, "OSC B", t.cobalt);
        drawSlab (g, { 604, 116, 170, 299 }, "MIXER", t.orange);
        drawSlab (g, { 786, 116, 340, 299 }, "FILTER", t.orange);
        drawCaption (g, "KEYBOARD TRACK", { 802.0f, 284.0f, 150.0f, 12.0f });
        drawCaption (g, "MODEL", { 966.0f, 284.0f, 140.0f, 12.0f });
        drawSlab (g, { 1138, 116, 346, 299 }, "VOICES", t.cobalt);
        drawSlab (g, { 52, 428, 230, 320 }, "POLY MOD", t.orange, 196.0f);
        drawCaption (g, "SOURCES", { 68.0f, 477.0f, 160.0f, 12.0f });
        drawCaption (g, "DESTINATIONS", { 68.0f, 599.0f, 160.0f, 12.0f });
        drawNote (g, "Per voice and at audio rate: the filter envelope and OSC B move OSC A's pitch, its pulse width and the cutoff.",
                  { 68.0f, 656.0f, 200.0f, 78.0f });
        drawSlab (g, { 294, 428, 370, 320 }, "LFO", t.teal);
        drawWell (g, { 496, 472, 152, 262 }, 11.0f, "WHEEL-MOD", t.teal);
        drawSlab (g, { 676, 428, 560, 320 }, "ENVELOPES", t.orange);
        drawWell (g, { 692, 472, 258, 262 }, 11.0f, "FILTER", t.orange);
        drawWell (g, { 962, 472, 258, 262 }, 11.0f, "AMPLIFIER", t.cobalt);
        drawSlab (g, { 1248, 428, 236, 320 }, "AMPLIFIER", t.orange);
        {
            // Named like the knobs beside it: on AFTERTOUCH's label line.
            LayoutScope s (nullptr, "caption STEREO");
            drawText (g, "STEREO", { 1398.0f, 715.0f, 72.0f, 18.0f }, Fonts::jost (8.5f, true, 0.08f), t.label, juce::Justification::centredTop);
        }
    }
    else if (tab == 1)
    {
        drawSlab (g, { 52, 116, 860, 388 }, "MODULATION MATRIX", t.orange);
        drawCaption (g, "SOURCE", { 96.0f, 162.0f, 200.0f, 12.0f });
        drawCaption (g, "DESTINATION", { 352.0f, 162.0f, 200.0f, 12.0f });
        drawCaption (g, "AMOUNT", { 590.0f, 162.0f, 200.0f, 12.0f });
        for (int slot = 1; slot <= P::kNumMatrixSlots; ++slot)
        {
            const float y = 182.0f + 38.0f * static_cast<float> (slot - 1);
            {
                LayoutScope s (nullptr, "slot " + juce::String (slot));
                drawText (g, juce::String (slot), { 68.0f, y, 20.0f, 28.0f }, Fonts::jost (12.0f, true), t.label, juce::Justification::centredLeft);
            }
            juce::Path arrow;
            arrow.startNewSubPath (326.0f, y + 14.0f);
            arrow.lineTo (342.0f, y + 14.0f);
            arrow.startNewSubPath (337.0f, y + 9.5f);
            arrow.lineTo (342.0f, y + 14.0f);
            arrow.lineTo (337.0f, y + 18.5f);
            g.setColour (t.caption);
            g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        drawSlab (g, { 924, 116, 560, 188 }, "LFO 2", t.teal);
        drawSlab (g, { 924, 316, 560, 188 }, "MOD ENVELOPE", t.violet);
        drawSlab (g, { 52, 516, 1432, 232 }, "ROUTING", t.cobalt, 400.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, "every slot of the matrix, from its source to its destination; thicker = more", { 420.0f, 532.0f, 1048.0f, 14.0f },
                      Fonts::jost (9.0f, false, 0.05f), t.caption, juce::Justification::centredRight);
        }
    }
    else if (tab == 2)
    {
        drawSlab (g, { 52, 116, 700, 300 }, "ARPEGGIATOR", t.orange);
        drawCaption (g, "MODE", { 68.0f, 200.0f, 200.0f, 12.0f });
        drawCaption (g, "RATE", { 68.0f, 260.0f, 120.0f, 12.0f });
        drawCaption (g, "OCTAVES", { 204.0f, 260.0f, 188.0f, 12.0f });
        drawNote (g, "Plays the held keys on the host's beat grid; with the transport stopped it runs free at the host's tempo (120 BPM when there is "
                     "none). LATCH keeps the chord after the keys are released; GATE sets the note length, SWING delays every second step.",
                  { 68.0f, 330.0f, 660.0f, 70.0f });
        drawSlab (g, { 764, 116, 720, 300 }, "PATTERN", t.cobalt);
        drawSlab (g, { 52, 428, 1432, 320 }, "KEYBOARD", t.orange, 700.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, juce::String::fromUTF8 ("click and drag to play  \xc2\xb7  lower on the key = louder"), { 720.0f, 446.0f, 570.0f, 14.0f },
                      Fonts::jost (9.0f, false, 0.05f), t.caption, juce::Justification::centredRight);
        }
    }
    else if (tab == 3)
    {
        drawSlab (g, { 52, 116, 470, 300 }, "OSCILLATOR EXTRAS", t.orange);
        drawCaption (g, "SUB OCTAVE", { 68.0f, 278.0f, 164.0f, 12.0f });
        drawNote (g, "SUB: a square one or two octaves under OSC A.  RING MOD: OSC A x OSC B.  FM: linear, through-zero, OSC B into OSC A.",
                  { 68.0f, 340.0f, 438.0f, 60.0f });
        drawSlab (g, { 534, 116, 470, 300 }, "FILTER EXTRAS", t.orange);
        drawCaption (g, "SLOPE", { 550.0f, 156.0f, 144.0f, 12.0f });
        drawCaption (g, "MODE", { 712.0f, 156.0f, 164.0f, 12.0f });
        drawSlab (g, { 1016, 116, 468, 300 }, "ENGINE", t.cobalt);
        drawCaption (g, "VCO CIRCUIT", { 1032.0f, 156.0f, 300.0f, 12.0f });
        drawCaption (g, "SOUND QUALITY  (OVERSAMPLING)", { 1032.0f, 212.0f, 300.0f, 12.0f });
        drawCaption (g, "VOICE MODE", { 1032.0f, 312.0f, 178.0f, 12.0f });
        drawCaption (g, "BEND UP (ST)", { 1222.0f, 312.0f, 112.0f, 12.0f });
        drawCaption (g, "BEND DOWN (ST)", { 1346.0f, 312.0f, 124.0f, 12.0f });
        drawSlab (g, { 52, 428, 1432, 320 }, "VOICE CALIBRATION", t.cobalt, 640.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, "each voice's tuning and cutoff trim, like the trimmers on the voice cards", { 660.0f, 446.0f, 808.0f, 14.0f },
                      Fonts::jost (9.0f, false, 0.05f), t.caption, juce::Justification::centredRight);
        }
        for (int v = 0; v < P::kNumTrims; ++v)
            drawWell (g, { 68.0f + 176.0f * static_cast<float> (v), 472.0f, 166.0f, 262.0f }, 11.0f);
    }
    else if (tab == 4)
    {
        drawSlab (g, { 52, 116, 1432, 148 }, "EFFECTS CHAIN", t.orange, 330.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, juce::String::fromUTF8 ("voice bus \xe2\x86\x92 FUZZ \xe2\x86\x92 the rack, in this order  \xc2\xb7  click a unit to edit it, "
                                                 "drag it to move it"),
                      { 340.0f, 132.0f, 1128.0f, 14.0f }, Fonts::jost (9.0f, false, 0.05f), t.caption, juce::Justification::centredRight);
        }
        // Arrows between the places of the chain.
        g.setColour (t.caption);
        for (int p = 0; p < 8; ++p)
        {
            const float x = 68.0f + static_cast<float> ((p + 1) * (FxRack::slotW + FxRack::gap)) - FxRack::gap * 0.5f;
            juce::Path arrow;
            arrow.startNewSubPath (x - 2.5f, 202.0f);
            arrow.lineTo (x + 2.0f, 206.0f);
            arrow.lineTo (x - 2.5f, 210.0f);
            g.strokePath (arrow, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }
        // The selected effect: its name, what it is, the names of its rows of keys.
        const int sel = fxRack != nullptr ? fxRack->getSelected() : fx::fuzz;
        const auto& sp = fx::spec (sel);
        drawSlab (g, { 52, 276, 1432, 472 }, fx::title (sel), fx::accent (sel), 1360.0f);
        drawNote (g, sp.about, { 68.0f, 320.0f, 880.0f, 52.0f });
        for (size_t i = 0; i < sp.choices.size(); ++i)
            drawCaption (g, sp.choices[i].label, { 68.0f, 380.0f + 40.0f * static_cast<float> (i), 100.0f, 28.0f });
    }
    else
    {
        drawSlab (g, { 52, 116, 760, 632 }, "MORPH", t.orange, 300.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, "drag the bird: the corner sounds blend by their distance", { 310.0f, 132.0f, 486.0f, 14.0f }, Fonts::jost (9.0f, false, 0.05f),
                      t.caption, juce::Justification::centredRight);
        }
        drawSlab (g, { 824, 116, 660, 300 }, "CORNERS", t.cobalt, 1010.0f);
        {
            LayoutScope s (nullptr, "hint");
            drawText (g, "the sound on the panel, kept in a corner", { 1020.0f, 132.0f, 448.0f, 14.0f }, Fonts::jost (9.0f, false, 0.05f), t.caption,
                      juce::Justification::centredRight);
        }
        for (int c = 0; c < AuguryModel::numCorners; ++c)
            drawWell (g, { 840.0f, 160.0f + 60.0f * static_cast<float> (c), 628.0f, 48.0f }, 10.0f);
        drawSlab (g, { 824, 428, 660, 320 }, "OMEN", t.orange, 940.0f);
        drawNote (g, "A reproducible variation of the sound on the panel: every unlocked group drifts by a seeded random walk whose size is "
                     "AMOUNT. Locked groups stay exactly as they are. Each omen is numbered; UNDO returns to the sound before it.",
                  { 840.0f, 472.0f, 628.0f, 44.0f });
        drawCaption (g, "AMOUNT", { 840.0f, 530.0f, 200.0f, 12.0f });
        drawCaption (g, "LOCKED GROUPS", { 840.0f, 586.0f, 200.0f, 12.0f });
    }

    // Performance strip, on the deck under the panel's edge.
    g.restoreState();
    drawSlab (g, { 52, 764, 1432, 224 }, {}, t.orange);
    drawCaseShadow (g);
    drawCaption (g, "PITCH", { 68.0f, 924.0f, 50.0f, 12.0f }, juce::Justification::centred);
    drawCaption (g, "MOD", { 120.0f, 924.0f, 50.0f, 12.0f }, juce::Justification::centred);
    for (float x : { 372.0f, 1164.0f, 1390.0f })
    {
        juce::ColourGradient line (t.slabEdge.withAlpha (0.0f), 0.0f, 784.0f, t.slabEdge.withAlpha (0.0f), 0.0f, 968.0f, false);
        line.addColour (0.5, t.dark ? juce::Colour (0x30ffffff) : t.shadow.withAlpha (0.14f));
        g.setGradientFill (line);
        g.fillRect (x, 784.0f, 1.0f, 184.0f);
    }
    drawCaption (g, "OUTPUT", { 1180.0f, 792.0f, 64.0f, 12.0f }, juce::Justification::centred);
    drawCaption (g, "SOUNDS", { 1262.0f, 784.0f, 118.0f, 12.0f }, juce::Justification::centred);
    {
        LayoutScope s (nullptr, "hint");
        drawText (g, juce::String::fromUTF8 ("click a sound family to browse it  \xc2\xb7  the sea swells with the live spectrum, 30 Hz \xe2\x80\x93 16 kHz"),
                  { 388.0f, 963.0f, 760.0f, 12.0f }, Fonts::jost (8.0f, false, 0.08f), t.caption, juce::Justification::centred);
    }
    drawBrand (g, { 1401.0f, 806.0f, 72.0f, 140.0f }, true, juce::RectanglePlacement::centred);

    // Footer.
    {
        LayoutScope s (nullptr, "footer");
        drawText (g, "ANALOG SOUL  /  DIGITAL PRECISION", { 66.0f, 996.0f, 400.0f, 18.0f }, Fonts::jost (8.5f, false, 0.3f), t.caption,
                  juce::Justification::centredLeft);
        drawText (g, "A TONAL LAB INSTRUMENT", { 900.0f, 996.0f, 230.0f, 18.0f }, Fonts::jost (8.5f, true, 0.3f), t.caption, juce::Justification::centredRight);
    }
    drawCaseCheeks (g);
}

//==============================================================================
// SpatialEditor

SpatialEditor::SpatialEditor (Augur5Processor& p) : AudioProcessorEditor (p), processor (p), canvas (p)
{
    if (! settingsLoaded)
    {
        settingsLoaded = true;
        setTheme (loadSavedTheme());
        reducedMotion = loadSavedReducedMotion();
        canvas.themeChanged();
    }
    refreshLook (look);
    setLookAndFeel (&look);
    openEditors().push_back (this);
    addAndMakeVisible (canvas);
    canvas.addMouseListener (this, true);
    canvas.onTheme = [] (ThemeId id) { applyTheme (id); };
    canvas.onReducedMotion = [] (bool on) {
        reducedMotion = on;
        saveSettings (themeId(), on);
        for (auto* e : openEditors())
            e->canvas.themeChanged();
    };

    const auto openFolder = [] {
        auto folder = augur5::PresetManager::getUserFolder();
        folder.createDirectory();
        folder.startAsProcess();
    };
    PresetPanel::Actions presetActions;
    presetActions.save = [this] { showSaveDialog(); };
    presetActions.install = [this] { showInstallPackDialog(); };
    presetActions.addFolder = [this] { showAddFolderDialog(); };
    presetActions.openFolder = openFolder;
    SettingsPanel::Actions settingsActions;
    settingsActions.currentScale = [this] { return static_cast<float> (getWidth()) / Canvas::width; };
    settingsActions.setScale = [this] (float s) {
        processor.setUiScaleChosen (true);
        setScale (s);
    };
    settingsActions.fitScale = [this] {
        processor.setUiScaleChosen (false);
        setScale (fitScale());
    };
    settingsActions.setTheme = [] (ThemeId id) { applyTheme (id); };
    settingsActions.setReducedMotion = [this] (bool on) { canvas.onReducedMotion (on); };
    settingsActions.setShowIds = [] (bool on) {
        showParameterIds = on;
        for (auto* e : openEditors())
            e->canvas.repaint();
    };
    settingsActions.save = presetActions.save;
    settingsActions.install = presetActions.install;
    settingsActions.addFolder = presetActions.addFolder;
    settingsActions.openFolder = openFolder;
    canvas.buildPanels (std::move (presetActions), std::move (settingsActions));

    setResizable (true, true);
    setResizeLimits (Canvas::width * 2 / 5, Canvas::height * 2 / 5, Canvas::width * 2, Canvas::height * 2);
    if (auto* c = getConstrainer())
        c->setFixedAspectRatio (static_cast<double> (Canvas::width) / Canvas::height);
    setScale (p.isUiScaleChosen() ? juce::jmin (p.getUiScale(), fitScale()) : fitScale());
    // Measurement only (with the frame meter on): AUGUR_SPATIAL_SCALE=<x> forces the size, beyond the screen if need be.
    if (juce::File::isAbsolutePath (juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_FRAMES", {})))
        if (const auto forced = juce::SystemStats::getEnvironmentVariable ("AUGUR_SPATIAL_SCALE", {}).getFloatValue(); forced > 0.0f)
            setScale (forced);
    lastTick = juce::Time::getMillisecondCounter();
    startTimerHz (30);
}

SpatialEditor::~SpatialEditor()
{
    stopTimer();
    auto& editors = openEditors();
    editors.erase (std::remove (editors.begin(), editors.end(), this), editors.end());
    canvas.removeMouseListener (this);
    setLookAndFeel (nullptr);
}

void SpatialEditor::applyTheme (ThemeId id)
{
    setTheme (id);
    saveSettings (id, reducedMotion);
    for (auto* e : openEditors())
    {
        refreshLook (e->look);
        e->canvas.themeChanged();
        e->repaint();
    }
}

void SpatialEditor::previewTheme (ThemeId id)
{
    settingsLoaded = true; // an editor opened later keeps it too
    setTheme (id);
    for (auto* e : openEditors())
    {
        refreshLook (e->look);
        e->canvas.themeChanged();
        e->repaint();
    }
}

float SpatialEditor::fitScale() const
{
    float scale = 1.0f;
    if (const auto* display = juce::Desktop::getInstance().getDisplays().getPrimaryDisplay())
    {
        const auto area = display->userBounds; // without the taskbar; minus the window's title bar
        scale = juce::jmin (static_cast<float> (area.getWidth() - 24) / Canvas::width, static_cast<float> (area.getHeight() - 48) / Canvas::height);
    }
    return juce::jlimit (0.4f, 1.25f, scale);
}

void SpatialEditor::setScale (float scale)
{
    scale = juce::jlimit (0.4f, 2.0f, scale);
    setSize (juce::roundToInt (Canvas::width * scale), juce::roundToInt (Canvas::height * scale));
}

void SpatialEditor::paint (juce::Graphics& g) { g.fillAll (theme().deskBottom); }

void SpatialEditor::resized()
{
    const float scale = static_cast<float> (getWidth()) / Canvas::width;
    canvas.setTransform (juce::AffineTransform::scale (scale));
    canvas.setBounds (0, 0, Canvas::width, Canvas::height);
    processor.setUiScale (scale);
}

void SpatialEditor::mouseDown (const juce::MouseEvent&)
{
    processor.getUndoManager().beginNewTransaction(); // every click-drag gesture is one undo step
}

void SpatialEditor::timerCallback()
{
    const auto now = juce::Time::getMillisecondCounter();
    const float dt = juce::jlimit (0.001f, 0.1f, static_cast<float> (now - lastTick) / 1000.0f);
    lastTick = now;
    canvas.tick (dt);
}

void SpatialEditor::showSaveDialog()
{
    saveDialog = std::make_unique<juce::AlertWindow> ("Save preset", "Preset name:", juce::MessageBoxIconType::NoIcon, this);
    saveDialog->addTextEditor ("name", processor.getPresets().getCurrentName());
    saveDialog->addButton ("Save", 1, juce::KeyPress (juce::KeyPress::returnKey));
    saveDialog->addButton ("Cancel", 0, juce::KeyPress (juce::KeyPress::escapeKey));
    juce::Component::SafePointer<SpatialEditor> safe (this);
    saveDialog->enterModalState (true, juce::ModalCallbackFunction::create ([safe] (int result) {
        if (safe == nullptr)
            return;
        if (result == 1 && safe->saveDialog != nullptr)
            safe->processor.getPresets().saveUser (safe->saveDialog->getTextEditorContents ("name"));
        safe->saveDialog.reset();
    }), false);
}

void SpatialEditor::showInstallPackDialog()
{
    packChooser = std::make_unique<juce::FileChooser> ("Install an AUGUR-5 expansion pack",
                                                        juce::File::getSpecialLocation (juce::File::userDesktopDirectory), "*.zip");
    juce::Component::SafePointer<SpatialEditor> safe (this);
    packChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles, [safe] (const juce::FileChooser& fc) {
        const auto file = fc.getResult();
        if (safe == nullptr || ! file.existsAsFile())
            return;
        const int count = augur5::PresetManager::installPack (file);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Expansion pack",
                                                count > 0 ? juce::String (count) + " presets installed. Open PRESETS to find them under the pack's name."
                                                          : juce::String ("This file is not an AUGUR-5 expansion pack."),
                                                "OK", safe.getComponent());
    });
}

void SpatialEditor::showAddFolderDialog()
{
    packChooser = std::make_unique<juce::FileChooser> ("Add a folder of AUGUR-5 presets", juce::File::getSpecialLocation (juce::File::userDesktopDirectory));
    juce::Component::SafePointer<SpatialEditor> safe (this);
    packChooser->launchAsync (juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectDirectories, [safe] (const juce::FileChooser& fc) {
        const auto folder = fc.getResult();
        if (safe == nullptr || ! folder.isDirectory())
            return;
        const int count = augur5::PresetManager::importFolder (folder);
        juce::AlertWindow::showMessageBoxAsync (juce::MessageBoxIconType::NoIcon, "Presets folder",
                                                count > 0 ? juce::String (count) + " presets added from \"" + folder.getFileName()
                                                                + "\". Open PRESETS to find them under that name."
                                                          : juce::String ("No AUGUR-5 presets (.augur5) were found in that folder."),
                                                "OK", safe.getComponent());
    });
}

} // namespace augur5::spatial
