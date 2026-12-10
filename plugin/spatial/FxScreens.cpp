#include "Pages.h"

#include "../Parameters.h"
#include "Engine/SynthParams.h"

#include <cmath>
#include <complex>

// The FX page: the chain of units and the live view of the selected effect.
namespace augur5::spatial
{

namespace
{
namespace P = augur5::params;

juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
juce::StringArray echoNumbers() { return { "1", "2", "3", "4", "5", "6", "7", "8", "9", "10", "11", "12" }; }

// A line of light: a wide faint stroke, then the line.
void strokeLight (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width)
{
    g.setColour (c.withAlpha (0.18f));
    g.strokePath (p, juce::PathStrokeType (width + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// The RE-201's MODE selector: the playback heads it uses (a bit per head).
constexpr int echoHeadMask[12] { 1, 2, 4, 6, 1, 2, 4, 3, 6, 5, 7, 0 };
} // namespace

//==============================================================================
namespace fx
{
const char* title (int id)
{
    static const char* const titles[count] { "DRIVE", "CHORUS", "PHASER", "FLANGER", "DELAY", "TAPE ECHO", "REVERB", "BUS COMP", "FUZZ" };
    return titles[juce::jlimit (0, count - 1, id)];
}

const char* onParam (int id)
{
    static const char* const ids[count] { P::fx_drive_on, P::fx_chorus_on, P::fx_phaser_on, P::fx_flanger_on, P::delay_on,
                                          P::fx_echo_on,  P::fx_reverb_on, P::fx_comp_on,   P::fuzz_on };
    return ids[juce::jlimit (0, count - 1, id)];
}

juce::Colour accent (int id)
{
    const auto& t = theme();
    switch (id)
    {
        case 0: return t.amber;
        case 1: return t.cobalt;
        case 2:
        case 3: return t.violet;
        case 4: return t.teal;
        case 5: return t.amber;
        case 6: return t.cobalt;
        default: return t.orange;
    }
}

const Spec& spec (int id)
{
    static const std::vector<Spec> specs {
        { "12AX7 triode stage (Koren equations), Tube Screamer clipper, tape hysteresis (Jiles-Atherton), wavefolder and bit-crusher. "
          "4x oversampled and level-compensated: DRIVE changes the colour, not the loudness.",
          { { P::fx_drive_model, "MODEL", P::driveModels } },
          { { P::fx_drive_amount, "DRIVE" }, { P::fx_drive_bias, "BIAS" }, { P::fx_drive_tone, "TONE" }, { P::fx_drive_output, "OUTPUT" },
            { P::fx_drive_mix, "MIX" } },
          {},
          {},
          { P::fx_drive_bias } },
        { "Bucket-brigade choruses: Juno-60 I, II and I+II (measured rates and delay spans), Dimension D (trapezoid LFO, inverted "
          "cross-feed) and the string-machine ensemble (three BBDs, two 3-phase LFOs).",
          { { P::fx_chorus_mode, "MODE", P::chorusModes } },
          { { P::fx_chorus_rate, "RATE" }, { P::fx_chorus_depth, "DEPTH" }, { P::fx_chorus_tone, "TONE" }, { P::fx_chorus_hiss, "BBD HISS" },
            { P::fx_chorus_width, "WIDTH" }, { P::fx_chorus_mix, "MIX" } },
          {},
          {},
          {} },
        { "All-pass cascade swept exponentially like the JFETs and OTAs of the Phase 90, the Small Stone (COLOR regeneration) and the "
          "Bi-Phase. Swept by its LFO or the input's envelope; SPREAD sets the stereo offset between the two cascades.",
          { { P::fx_phaser_stages, "STAGES", P::phaserStages }, { P::fx_phaser_lfo, "SWEEP", P::phaserLfos } },
          { { P::fx_phaser_rate, "RATE" }, { P::fx_phaser_depth, "DEPTH" }, { P::fx_phaser_center, "MANUAL" }, { P::fx_phaser_feedback, "COLOR" },
            { P::fx_phaser_spread, "SPREAD" }, { P::fx_phaser_mix, "MIX" } },
          { { P::fx_phaser_sync, "SYNC" } },
          { { P::fx_phaser_division, "NOTE" } },
          { P::fx_phaser_feedback } },
        { "BBD flanger with positive or negative regeneration, or two-machine tape flanging: the dry path waits at MANUAL and the swept "
          "path crosses it, so the comb collapses through zero.",
          {},
          { { P::fx_flanger_rate, "RATE" }, { P::fx_flanger_depth, "DEPTH" }, { P::fx_flanger_manual, "MANUAL" }, { P::fx_flanger_feedback, "REGEN" },
            { P::fx_flanger_spread, "SPREAD" }, { P::fx_flanger_mix, "MIX" } },
          { { P::fx_flanger_sync, "SYNC" }, { P::fx_flanger_tz, "THROUGH-ZERO" } },
          { { P::fx_flanger_division, "NOTE" } },
          { P::fx_flanger_feedback } },
        { "AUGUR's stereo tape delay: a clean digital line with a darkening, slightly saturated feedback path; free time or host-synced "
          "divisions, and optional ping-pong between the channels.",
          {},
          { { P::delay_time, "TIME" }, { P::delay_fb, "FEEDBACK" }, { P::delay_mix, "MIX" } },
          { { P::delay_sync, "SYNC" }, { P::delay_pingpong, "PING-PONG" } },
          { { P::delay_div, "NOTE" } },
          {} },
        { "The space echo's 12-position MODE selector: three playback heads at the RE-201 spacing (1 : 1.90 : 2.75), one motor for all "
          "(it glides when REPEAT RATE moves), wow and flutter, tape saturation in the loop and the spring tank.",
          { { P::fx_echo_mode, "MODE", echoNumbers } },
          { { P::fx_echo_time, "REPEAT RATE" }, { P::fx_echo_intensity, "INTENSITY" }, { P::fx_echo_sat, "SATURATION" }, { P::fx_echo_wow, "WOW" },
            { P::fx_echo_flutter, "FLUTTER" }, { P::fx_echo_bass, "BASS" }, { P::fx_echo_treble, "TREBLE" }, { P::fx_echo_age, "TAPE AGE" },
            { P::fx_echo_width, "WIDTH" }, { P::fx_echo_spring, "SPRING" }, { P::fx_echo_mix, "MIX" } },
          { { P::fx_echo_sync, "SYNC" } },
          { { P::fx_echo_division, "NOTE" } },
          { P::fx_echo_bass, P::fx_echo_treble } },
        { "Dattorro plate (the AES 1997 tank); room and hall: an 8-line feedback delay network with Householder mixing, two-band decay "
          "and modulated lines; shimmer: a pitch shifter inside the loop; spring: a three-spring tank with its chirped dispersion.",
          { { P::fx_reverb_type, "TYPE", P::reverbTypes } },
          { { P::fx_reverb_size, "SIZE" }, { P::fx_reverb_decay, "DECAY" }, { P::fx_reverb_predelay, "PRE-DELAY" }, { P::fx_reverb_damp, "DAMPING" },
            { P::fx_reverb_lowcut, "LOW CUT" }, { P::fx_reverb_mod, "MOD" }, { P::fx_reverb_width, "WIDTH" }, { P::fx_reverb_shimmer, "SHIMMER" },
            { P::fx_reverb_mix, "MIX" } },
          { { P::fx_reverb_freeze, "FREEZE" } },
          { { P::fx_reverb_pitch, "PITCH" } },
          {} },
        { "Bus compressor of the G-console lineage: a VCA with feedback detection (the glue), stepped attack and release, "
          "program-dependent AUTO release, side-chain high-pass and parallel mix.",
          { { P::fx_comp_ratio, "RATIO", P::compRatios }, { P::fx_comp_attack, "ATTACK", P::compAttacks }, { P::fx_comp_release, "RELEASE", P::compReleases } },
          { { P::fx_comp_threshold, "THRESHOLD" }, { P::fx_comp_makeup, "MAKE-UP" }, { P::fx_comp_schpf, "SC HPF" }, { P::fx_comp_mix, "MIX" } },
          {},
          {},
          {} },
        { "The wall-of-sound pedal on the voice bus, before the rack: input stage, two cascaded diode clipping stages, the passive tone "
          "stack that scoops the mids around 1 kHz and a recovery stage. 8x oversampled with ADAA clippers.",
          {},
          { { P::fuzz_sustain, "SUSTAIN" }, { P::fuzz_tone, "TONE" }, { P::fuzz_volume, "VOLUME" }, { P::fuzz_mix, "MIX" } },
          {},
          {},
          {} },
    };
    return specs[static_cast<size_t> (juce::jlimit (0, count - 1, id))];
}
} // namespace fx

//==============================================================================
// FxSlot

FxSlot::FxSlot (FxRack& r, APVTS& state, int i) : rack (r), id (i), on (state, fx::onParam (i))
{
    setRepaintsOnMouseActivity (false);
    setMouseCursor (id == fx::fuzz ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::DraggingHandCursor);
    setTooltip (id == fx::fuzz ? juce::String ("FUZZ sits on the voice bus, before the rack. Click to edit it")
                               : juce::String ("Click to edit this effect; drag it along the chain to move it"));
    active = on.index() == 1;
}

void FxSlot::setPlace (int p)
{
    if (position == p)
        return;
    position = p;
    repaint();
}

void FxSlot::setSelected (bool s)
{
    if (selected == s)
        return;
    selected = s;
    light.target = s ? 1.0f : 0.0f;
    if (reducedMotion)
        light.snap (light.target);
    repaint();
}

void FxSlot::paint (juce::Graphics& g)
{
    const juce::String name (fx::title (id));
    LayoutScope scope (this, "fx unit " + name);
    const auto& t = theme();
    const auto accent = fx::accent (id);
    const auto r = getLocalBounds().toFloat().reduced (2.5f);
    recordArea (getLocalBounds().toFloat(), "fx unit " + name, 6.0f);
    constexpr float corner = 10.0f;
    if (lift.value > 0.01f)
        drawSoftShadow (g, r, corner, 0.2f * lift.value, 6.0f * lift.value, 10.0f * lift.value);
    drawKeyFace (g, r, corner, accent, 0.0f, 0.0f, hover.value);

    // Selected: a lit edge and a bar of light along the bottom, both inside the unit.
    if (light.value > 0.01f)
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path shape;
        shape.addRoundedRectangle (r, corner);
        g.reduceClipRegion (shape);
        g.setColour (accent.withAlpha ((t.dark ? 0.16f : 0.09f) * light.value));
        g.fillRect (r);
        const juce::Rectangle<float> bar (r.getX() + 14.0f, r.getBottom() - 5.0f, r.getWidth() - 28.0f, 3.0f);
        drawGlow (g, bar.getCentre(), 26.0f, accent, (t.dark ? 0.7f : 0.45f) * light.value);
        g.setColour (accent.withAlpha (light.value));
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (accent.withAlpha (0.9f * light.value));
        g.drawRoundedRectangle (r.reduced (0.8f), corner - 0.8f, 1.6f);
    }

    drawText (g, id == fx::fuzz ? juce::String ("PRE") : juce::String (position + 1), { r.getX() + 10.0f, r.getY() + 7.0f, 40.0f, 13.0f },
              Fonts::mono (9.0f), t.caption, juce::Justification::centredLeft);
    if (id != fx::fuzz)
    {
        // Grip: this unit can be dragged.
        g.setColour (t.caption.withAlpha (0.7f));
        for (int i = 0; i < 3; ++i)
            g.fillRoundedRectangle (r.getRight() - 22.0f, r.getY() + 9.0f + 3.5f * static_cast<float> (i), 11.0f, 1.2f, 0.6f);
    }
    drawText (g, name, { r.getX() + 10.0f, r.getY() + 24.0f, r.getWidth() - 20.0f, 18.0f }, Fonts::jost (11.5f, true, 0.12f),
              active ? t.ink : t.caption, juce::Justification::centredLeft);
}

void FxSlot::mouseDown (const juce::MouseEvent&) { rack.select (id); }

void FxSlot::mouseDrag (const juce::MouseEvent& e)
{
    if (id == fx::fuzz || e.getDistanceFromDragStart() < 6)
        return;
    lift.target = 1.0f;
    rack.drag (id, e.getEventRelativeTo (&rack).x - e.getMouseDownX());
}

void FxSlot::mouseUp (const juce::MouseEvent&)
{
    lift.target = 0.0f;
    rack.drop();
}

void FxSlot::animate (float dt)
{
    const bool nowActive = on.index() == 1;
    bool changed = nowActive != active;
    active = nowActive;
    if (reducedMotion)
    {
        light.snap (light.target);
        lift.snap (lift.target);
    }
    if (light.moving() || hover.moving() || lift.moving())
    {
        light.step (dt, 0.16f);
        hover.step (dt, 0.14f);
        lift.step (dt, 0.18f);
        changed = true;
    }
    if (changed)
        repaint();
}

//==============================================================================
// FxRack

FxRack::FxRack (APVTS& state, FxLive& l) : live (l)
{
    setInterceptsMouseClicks (false, true);
    for (int i = 0; i < fx::count; ++i)
    {
        slots.push_back (std::make_unique<FxSlot> (*this, state, i));
        addAndMakeVisible (*slots.back());
    }
    if (live.getOrder)
        order = live.getOrder();
    layout();
    slots[static_cast<size_t> (selected)]->setSelected (true);
}

namespace
{
juce::Rectangle<int> placeBounds (int place) // 0 = FUZZ, 1..8 the rack
{
    return { place * (FxRack::slotW + FxRack::gap), 2, FxRack::slotW, FxRack::slotH };
}
} // namespace

void FxRack::layout()
{
    slots[static_cast<size_t> (fx::fuzz)]->setBounds (placeBounds (0));
    for (int p = 0; p < 8; ++p)
    {
        auto& s = *slots[static_cast<size_t> (order[static_cast<size_t> (p)])];
        s.setPlace (p);
        if (s.getId() != dragging)
            s.setBounds (placeBounds (p + 1));
    }
}

void FxRack::select (int id)
{
    selected = juce::jlimit (0, fx::count - 1, id);
    for (auto& s : slots)
        s->setSelected (s->getId() == selected);
    if (onSelect)
        onSelect (selected);
}

void FxRack::drag (int id, int leftX)
{
    dragging = id;
    const int step = slotW + gap;
    const int x = juce::jlimit (placeBounds (1).getX(), placeBounds (8).getX(), leftX);
    slots[static_cast<size_t> (id)]->setTopLeftPosition (x, 2);
    slots[static_cast<size_t> (id)]->toFront (false);
    const int target = juce::jlimit (0, 7, (x + step / 2) / step - 1);
    std::vector<int> v (order.begin(), order.end());
    const auto it = std::find (v.begin(), v.end(), id);
    if (it != v.end() && static_cast<int> (std::distance (v.begin(), it)) != target)
    {
        v.erase (it);
        v.insert (v.begin() + target, id);
        std::copy (v.begin(), v.end(), order.begin());
    }
    layout();
}

void FxRack::drop()
{
    if (dragging < 0)
        return;
    dragging = -1;
    layout();
    if (live.setOrder)
        live.setOrder (order);
}

void FxRack::animate (float dt)
{
    if (dragging < 0 && live.getOrder)
    {
        const auto current = live.getOrder();
        if (current != order)
        {
            order = current; // a preset, a session, undo
            layout();
        }
    }
    for (auto& s : slots)
        s->animate (dt);
}

//==============================================================================
// FxScreen

FxScreen::FxScreen (APVTS& s, FxLive& l) : state (s), live (l) { setInterceptsMouseClicks (false, false); }

void FxScreen::setEffect (int fxId)
{
    id = juce::jlimit (0, fx::count - 1, fxId);
    shownInputs.clear();
    repaint();
}

float FxScreen::raw (const char* paramId) const
{
    const auto* v = state.getRawParameterValue (paramId);
    return v != nullptr ? v->load() : 0.0f;
}

std::vector<float> FxScreen::inputs() const
{
    const auto& sp = fx::spec (id);
    std::vector<float> v;
    v.reserve (24);
    v.push_back (raw (fx::onParam (id)));
    for (const auto& c : sp.choices)
        v.push_back (raw (c.id));
    for (const auto& k : sp.knobs)
        v.push_back (raw (k.id));
    for (const auto& k : sp.keys)
        v.push_back (raw (k.id));
    for (const auto& k : sp.screens)
        v.push_back (raw (k.id));
    switch (id)
    {
        case 2: v.push_back (v.front() > 0.5f && live.phaserHz ? std::round (live.phaserHz()) : 0.0f); break;
        case 3: v.push_back (v.front() > 0.5f && live.flangerMs ? std::round (live.flangerMs() * 100.0f) : 0.0f); break;
        case 4: v.push_back (live.tempo ? static_cast<float> (live.tempo()) : 120.0f); break;
        case 5: v.push_back (v.front() > 0.5f && live.echoHeadMs ? std::round (live.echoHeadMs()) : 0.0f); break;
        case 7: v.push_back (std::round (gainReduction * 10.0f)); break;
        default: break;
    }
    v.push_back (static_cast<float> (themeId()));
    return v;
}

void FxScreen::animate (float dt)
{
    const bool on = raw (fx::onParam (id)) > 0.5f;
    const bool moving = on && (id == 1 || id == 5) && ! reducedMotion; // the chorus's lines and the tape run
    if (moving)
        clock += dt;
    if (id == 7 && live.compGainReduction)
        gainReduction += 0.3f * (live.compGainReduction() - gainReduction);
    auto now = inputs();
    if (moving || now != shownInputs)
    {
        shownInputs = std::move (now);
        repaint();
    }
}

void FxScreen::header (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& left, const juce::String& right) const
{
    const auto& t = theme();
    const float w = r.getWidth() - 32.0f;
    drawText (g, left, { r.getX() + 16.0f, r.getY() + 12.0f, w * 0.6f, 14.0f }, Fonts::jost (9.0f, true, 0.16f), t.screenText,
              juce::Justification::centredLeft);
    drawText (g, right, { r.getRight() - 16.0f - w * 0.36f, r.getY() + 12.0f, w * 0.36f, 14.0f }, Fonts::mono (9.0f), emissive (fx::accent (id)),
              juce::Justification::centredRight);
}

void FxScreen::curve (juce::Graphics& g, juce::Rectangle<float> plot, const std::function<float (float)>& f, juce::Colour c, float lo, float hi,
                      bool fill) const
{
    juce::Path p;
    constexpr int n = 240;
    for (int i = 0; i <= n; ++i)
    {
        const float x = static_cast<float> (i) / n;
        const float y = juce::jlimit (lo, hi, f (x));
        const juce::Point<float> pt (plot.getX() + x * plot.getWidth(), plot.getBottom() - (y - lo) / (hi - lo) * plot.getHeight());
        if (i == 0)
            p.startNewSubPath (pt);
        else
            p.lineTo (pt);
    }
    if (fill)
    {
        juce::Path area (p);
        area.lineTo (plot.getRight(), plot.getBottom());
        area.lineTo (plot.getX(), plot.getBottom());
        area.closeSubPath();
        g.setGradientFill (juce::ColourGradient (c.withAlpha (0.22f), 0.0f, plot.getY(), c.withAlpha (0.0f), 0.0f, plot.getBottom(), false));
        g.fillPath (area);
    }
    strokeLight (g, p, c, 1.6f);
}

void FxScreen::freqAxis (juce::Graphics& g, juce::Rectangle<float> plot) const
{
    const auto& t = theme();
    for (const auto& [f, text] : { std::pair { 100.0f, "100 Hz" }, std::pair { 1000.0f, "1 kHz" }, std::pair { 10000.0f, "10 kHz" } })
    {
        const float x = plot.getX() + plot.getWidth() * std::log10 (f / 20.0f) / 3.0f;
        drawText (g, text, { x - 30.0f, plot.getBottom() + 6.0f, 60.0f, 12.0f }, Fonts::mono (8.0f), t.screenCaption, juce::Justification::centred);
    }
}

void FxScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "fx screen");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto plot = juce::Rectangle<float> (r.getX() + 30.0f, r.getY() + 50.0f, r.getWidth() - 60.0f, r.getHeight() - 86.0f);
    body.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 10.0f);
        cg.setColour (t.screenGrid);
        for (int i = 0; i <= 4; ++i)
        {
            const float y = plot.getY() + plot.getHeight() * static_cast<float> (i) / 4.0f;
            const float x = plot.getX() + plot.getWidth() * static_cast<float> (i) / 4.0f;
            cg.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
            cg.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
        }
    });

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
    const auto accent = emissive (fx::accent (id));
    const bool on = raw (fx::onParam (id)) > 0.5f;
    const auto dimText = t.screenCaption;

    switch (id)
    {
        case 0: // DRIVE: the transfer curve at its drive, bias and model
        {
            const int model = juce::roundToInt (raw (P::fx_drive_model));
            const float amountDb = raw (P::fx_drive_amount);
            const float gain = juce::Decibels::decibelsToGain (amountDb);
            const float bias = raw (P::fx_drive_bias);
            header (g, r, u8 ("TRANSFER CURVE  (IN \xe2\x86\x92 OUT)"), P::driveModels()[model] + "  +" + juce::String (amountDb, 1) + " dB");
            g.setColour (t.screenGrid.brighter (0.3f));
            g.drawLine (plot.getX(), plot.getBottom(), plot.getRight(), plot.getY(), 1.0f);
            curve (g, plot, [&] (float x01) {
                const float x = (x01 * 2.0f - 1.0f) * gain;
                switch (model)
                {
                    case 0: return std::tanh (x + 0.105f * x * x * (0.5f - 0.5f * bias));
                    case 1: return (x > 0.0f ? 1.0f : 0.8f + 0.2f * (1.0f - bias)) * std::asinh (2.5f * x) / std::asinh (2.5f * gain);
                    case 2: return std::tanh (0.8f * x) * (1.0f - 0.25f * (0.5f - 0.5f * bias) * std::exp (-8.0f * x * x));
                    case 3: return std::sin (0.5f * juce::MathConstants<float>::pi * (x + 0.5f * bias));
                    default:
                    {
                        const float levels = std::exp2 (16.0f - 14.0f * juce::jlimit (0.0f, 1.0f, amountDb / 48.0f) - 1.0f);
                        return std::round ((x01 * 2.0f - 1.0f) * levels) / levels;
                    }
                }
            }, accent, -1.0f, 1.0f, false);
            break;
        }
        case 1: // CHORUS: each BBD line's delay moving with its LFO
        {
            const int mode = juce::jlimit (0, 4, juce::roundToInt (raw (P::fx_chorus_mode)));
            const float rate = raw (P::fx_chorus_rate), depth = raw (P::fx_chorus_depth);
            header (g, r, "BBD DELAY LINES  (LIVE)", P::chorusModes()[mode]);
            const float hz[] { 0.513f, 0.863f, 9.75f, 0.25f, 0.6f };
            const int lines = mode == 4 ? 3 : 2;
            for (int l = 0; l < lines; ++l)
            {
                const float y = plot.getY() + plot.getHeight() * static_cast<float> (l + 1) / static_cast<float> (lines + 1);
                g.setColour (t.screenGrid.brighter (0.4f));
                g.fillRect (plot.getX(), y, plot.getWidth(), 1.0f);
                const float ph = static_cast<float> (clock * hz[mode] * rate) + (lines == 3 ? static_cast<float> (l) / 3.0f : (l == 1 ? 0.5f : 0.0f));
                const float m = mode == 3 ? juce::jlimit (-1.0f, 1.0f, 1.6f * (2.0f * std::abs (2.0f * (ph - std::floor (ph)) - 1.0f) - 1.0f))
                                          : std::sin (juce::MathConstants<float>::twoPi * ph);
                const float x = plot.getCentreX() + m * depth * 0.19f * plot.getWidth();
                drawGlow (g, { x, y }, 20.0f, accent, on ? 0.9f : 0.4f);
                g.setColour (on ? accent : dimText);
                g.fillEllipse (x - 5.0f, y - 5.0f, 10.0f, 10.0f);
                g.setColour (juce::Colours::white.withAlpha (on ? 0.9f : 0.4f));
                g.fillEllipse (x - 2.0f, y - 2.0f, 4.0f, 4.0f);
                drawText (g, lines == 3 ? "BBD " + juce::String (l + 1) : (l == 0 ? juce::String ("LEFT") : juce::String ("RIGHT")),
                          { plot.getX(), y - 22.0f, 90.0f, 13.0f }, Fonts::jost (8.5f, true, 0.12f), dimText, juce::Justification::centredLeft);
            }
            break;
        }
        case 2: // PHASER: |H(f)| at the current sweep
        {
            // The engine's sweep while the phaser runs; its MANUAL centre while it is off.
            const float sweep = on && live.phaserHz ? live.phaserHz() : 0.0f;
            const float fc = sweep >= 20.0f ? sweep : raw (P::fx_phaser_center);
            header (g, r, u8 ("RESPONSE  20 Hz \xe2\x80\x93 20 kHz"), "SWEEP " + juce::String (juce::roundToInt (fc)) + " Hz");
            const int stages = P::phaserStages()[juce::jlimit (0, 3, juce::roundToInt (raw (P::fx_phaser_stages)))].getIntValue();
            const float mix = raw (P::fx_phaser_mix), fb = raw (P::fx_phaser_feedback);
            curve (g, plot, [&] (float x) {
                const float f = 20.0f * std::pow (1000.0f, x);
                const float phi = -2.0f * static_cast<float> (stages) * std::atan (f / fc);
                const std::complex<float> ap = std::polar (1.0f, phi);
                const std::complex<float> shifted = ap / (1.0f - fb * ap);
                return juce::Decibels::gainToDecibels (std::abs ((1.0f - mix) + mix * shifted), -60.0f);
            }, accent, -36.0f, 12.0f, true);
            freqAxis (g, plot);
            break;
        }
        case 3: // FLANGER: the comb at the current delay
        {
            const float liveMs = on && live.flangerMs ? live.flangerMs() : 0.0f;
            const float ms = liveMs > 0.01f ? liveMs : raw (P::fx_flanger_manual);
            header (g, r, "COMB FILTER", "DELAY " + juce::String (ms, 2) + " ms");
            const float d = ms * 0.001f, mix = raw (P::fx_flanger_mix), fb = raw (P::fx_flanger_feedback);
            const bool tz = raw (P::fx_flanger_tz) > 0.5f;
            curve (g, plot, [&] (float x) {
                const float f = 20.0f * std::pow (1000.0f, x);
                const std::complex<float> z = std::polar (1.0f, -juce::MathConstants<float>::twoPi * f * d);
                const std::complex<float> wet = z / (1.0f - fb * z);
                return juce::Decibels::gainToDecibels (std::abs ((1.0f - 0.5f * mix) + 0.5f * mix * (tz ? -wet : wet)), -60.0f);
            }, accent, -36.0f, 12.0f, true);
            freqAxis (g, plot);
            break;
        }
        case 4: // DELAY: the dry hit, then the repeats as they fade
        {
            const bool sync = raw (P::delay_sync) > 0.5f;
            const bool ping = raw (P::delay_pingpong) > 0.5f;
            const double beats = augur::delaySyncBeats[static_cast<size_t> (juce::jlimit (0, 11, juce::roundToInt (raw (P::delay_div))))];
            const double bpm = live.tempo ? juce::jmax (20.0, live.tempo()) : 120.0;
            const float seconds = sync ? static_cast<float> (beats * 60.0 / bpm) : raw (P::delay_time);
            const float fb = raw (P::delay_fb), mix = raw (P::delay_mix);
            header (g, r, ping ? juce::String ("REPEATS  (PING-PONG)") : juce::String ("REPEATS"), juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms");
            const float window = juce::jmax (0.5f, seconds * 8.5f);
            const float mid = plot.getCentreY();
            g.setColour (t.screenGrid.brighter (0.4f));
            g.fillRect (plot.getX(), mid, plot.getWidth(), 1.0f);
            drawText (g, "L", { plot.getX() - 22.0f, plot.getY(), 14.0f, 13.0f }, Fonts::mono (9.0f), dimText, juce::Justification::centred);
            drawText (g, "R", { plot.getX() - 22.0f, plot.getBottom() - 13.0f, 14.0f, 13.0f }, Fonts::mono (9.0f), dimText, juce::Justification::centred);
            const auto bar = [&] (float time, float amp, bool right, juce::Colour c) {
                const float x = plot.getX() + plot.getWidth() * time / window;
                const float h = plot.getHeight() * 0.46f * amp;
                g.setColour (c);
                g.fillRoundedRectangle (x - 2.5f, right ? mid + 1.0f : mid - h, 5.0f, h, 2.5f);
                if (! ping)
                    g.fillRoundedRectangle (x - 2.5f, mid + 1.0f, 5.0f, h, 2.5f);
            };
            bar (0.0f, 1.0f - 0.5f * mix, false, t.screenText.withAlpha (0.6f));
            float amp = mix;
            for (int n = 1; n < 24; ++n)
            {
                const float time = seconds * static_cast<float> (n);
                if (time > window || amp < 0.01f)
                    break;
                bar (time, amp, ping && n % 2 == 0, accent);
                amp *= fb;
            }
            break;
        }
        case 5: // TAPE ECHO: the loop, the heads the MODE uses, the spring tank
        {
            const int mode = juce::jlimit (0, 11, juce::roundToInt (raw (P::fx_echo_mode)));
            // The motor's head 1 while the echo runs (it glides); REPEAT RATE itself while it is off.
            const float liveHead = on && live.echoHeadMs ? live.echoHeadMs() : 0.0f;
            const float head = liveHead >= 20.0f ? liveHead : raw (P::fx_echo_time);
            const bool spring = mode >= 4 && raw (P::fx_echo_spring) > 0.001f;
            header (g, r, "TAPE LOOP  (MODE " + juce::String (mode + 1) + ")", P::echoModes()[mode].fromFirstOccurrenceOf (" ", false, false).trim());
            const juce::Rectangle<float> loop (plot.getX() + 20.0f, plot.getY() + 46.0f, plot.getWidth() - 40.0f, plot.getHeight() * 0.36f);
            g.setColour (accent.withAlpha (0.45f));
            g.drawRoundedRectangle (loop, loop.getHeight() * 0.5f, 2.5f);
            const float spin = static_cast<float> (std::fmod (clock * 177.0 / juce::jmax (25.0f, head), 1.0));
            g.setColour (t.screenText.withAlpha (0.55f));
            for (int k = 0; k < 14; ++k)
            {
                const float u = std::fmod (spin + static_cast<float> (k) / 14.0f, 1.0f);
                g.fillEllipse (loop.getX() + loop.getHeight() * 0.5f + u * (loop.getWidth() - loop.getHeight()) - 1.8f, loop.getBottom() - 1.8f, 3.6f, 3.6f);
            }
            const float ratios[] { 1.0f, 1.90f, 2.75f };
            const float x0 = loop.getX() + loop.getWidth() * 0.12f, span = loop.getWidth() * 0.27f;
            const auto headBlock = [&] (float x, const juce::String& text, bool used, const juce::String& under) {
                if (used)
                    drawGlow (g, { x, loop.getY() }, 16.0f, accent, 0.8f);
                g.setColour (used ? accent : t.screenGrid.brighter (0.5f));
                g.fillRoundedRectangle (x - 6.0f, loop.getY() - 9.0f, 12.0f, 18.0f, 2.5f);
                drawText (g, text, { x - 28.0f, loop.getY() - 32.0f, 56.0f, 13.0f }, Fonts::jost (9.0f, true, 0.1f), used ? t.screenText : dimText,
                          juce::Justification::centred);
                if (under.isNotEmpty())
                    drawText (g, under, { x - 36.0f, loop.getY() + 14.0f, 72.0f, 13.0f }, Fonts::mono (8.5f), used ? accent : dimText,
                              juce::Justification::centred);
            };
            headBlock (x0, "REC", true, {});
            for (int h = 0; h < 3; ++h)
                headBlock (x0 + span * ratios[h], "H" + juce::String (h + 1), (echoHeadMask[mode] >> h & 1) != 0,
                           juce::String (juce::roundToInt (head * ratios[h])) + " ms");

            const juce::Rectangle<float> tank (plot.getX() + 40.0f, loop.getBottom() + 40.0f, plot.getWidth() - 80.0f, 38.0f);
            g.setColour (spring ? accent.withAlpha (0.1f) : t.screenGrid.withAlpha (0.5f));
            g.fillRoundedRectangle (tank, 6.0f);
            g.setColour (spring ? accent.withAlpha (0.55f) : t.screenGrid.brighter (0.3f));
            g.drawRoundedRectangle (tank, 6.0f, 1.0f);
            juce::Path coil;
            const float wobble = spring ? 1.5f * std::sin (static_cast<float> (clock) * 9.0f) : 0.0f;
            for (int i = 0; i <= 180; ++i)
            {
                const float u = static_cast<float> (i) / 180.0f;
                const float x = tank.getX() + 18.0f + u * (tank.getWidth() - 36.0f);
                const float y = tank.getCentreY() + (8.0f + wobble * std::sin (u * 9.0f)) * std::sin (u * juce::MathConstants<float>::twoPi * 22.0f);
                if (i == 0)
                    coil.startNewSubPath (x, y);
                else
                    coil.lineTo (x, y);
            }
            g.setColour (spring ? accent : dimText.withAlpha (0.6f));
            g.strokePath (coil, juce::PathStrokeType (1.0f));
            drawText (g, spring ? "SPRING  " + juce::String (juce::roundToInt (raw (P::fx_echo_spring) * 100.0f)) + " %" : juce::String ("SPRING OFF"),
                      { tank.getX(), tank.getBottom() + 8.0f, tank.getWidth(), 13.0f }, Fonts::jost (8.5f, true, 0.14f), dimText,
                      juce::Justification::centred);
            break;
        }
        case 6: // REVERB: how the lows and the highs decay
        {
            const float decay = raw (P::fx_reverb_decay), damp = raw (P::fx_reverb_damp);
            const bool freeze = raw (P::fx_reverb_freeze) > 0.5f;
            const int type = juce::jlimit (0, 4, juce::roundToInt (raw (P::fx_reverb_type)));
            const float window = juce::jmax (2.0f, decay * 1.5f);
            header (g, r, freeze ? juce::String ("FROZEN") : P::reverbTypes()[type] + "  (LOWS / HIGHS)",
                    "0 - " + juce::String (window, 1) + " s");
            const float alpha = 1.0f - 0.9f * damp;
            curve (g, plot, [&] (float x) { return freeze ? 0.0f : juce::jmax (-60.0f, -60.0f * x * window / decay); }, accent, -60.0f, 0.0f, true);
            curve (g, plot, [&] (float x) { return freeze ? 0.0f : juce::jmax (-60.0f, -60.0f * x * window / (decay * alpha)); }, t.screenText.withAlpha (0.7f),
                   -60.0f, 0.0f, false);
            break;
        }
        case 7: // BUS COMP: the gain reduction meter
        {
            header (g, r, "GAIN REDUCTION", (gainReduction >= 0.05f ? "-" + juce::String (gainReduction, 1) : juce::String ("0.0")) + " dB");
            const juce::Point<float> c (plot.getCentreX(), plot.getBottom() - 8.0f);
            const float radius = juce::jmin (plot.getWidth() * 0.44f, plot.getHeight() * 0.8f);
            juce::Path arc;
            arc.addCentredArc (c.x, c.y, radius, radius, 0.0f, -1.1f, 1.1f, true);
            g.setColour (t.screenGrid.brighter (0.5f));
            g.strokePath (arc, juce::PathStrokeType (2.0f));
            for (int db = 0; db <= 20; db += 4)
            {
                const float a = -1.1f + 2.2f * (1.0f - static_cast<float> (db) / 20.0f);
                g.setColour (dimText);
                g.drawLine ({ c.getPointOnCircumference (radius, a), c.getPointOnCircumference (radius - 10.0f, a) }, 1.2f);
                drawText (g, juce::String (db), juce::Rectangle<float> (30.0f, 13.0f).withCentre (c.getPointOnCircumference (radius + 16.0f, a)),
                          Fonts::mono (8.5f), dimText, juce::Justification::centred);
            }
            const float a = -1.1f + 2.2f * (1.0f - juce::jlimit (0.0f, 20.0f, gainReduction) / 20.0f);
            juce::Path needle;
            needle.startNewSubPath (c);
            needle.lineTo (c.getPointOnCircumference (radius - 4.0f, a));
            strokeLight (g, needle, accent, 1.8f);
            g.setColour (t.screenText);
            g.fillEllipse (c.x - 4.5f, c.y - 4.5f, 9.0f, 9.0f);
            break;
        }
        default: // FUZZ: the two clipping stages, then the tone stack's response
        {
            const float sustain = raw (P::fuzz_sustain), tone = raw (P::fuzz_tone);
            header (g, r, u8 ("TWO CLIPPING STAGES  (IN \xe2\x86\x92 OUT)"), "TONE " + juce::String (juce::roundToInt (tone * 100.0f)) + " %");
            const auto top = plot.withHeight (plot.getHeight() * 0.5f);
            const auto bottom = plot.withTrimmedTop (plot.getHeight() * 0.66f);
            const float gain1 = 2.0f * std::exp2 (sustain * 6.6f);
            const auto clipFn = [] (float x) { return x / std::sqrt (1.0f + x * x); };
            const float norm = clipFn (12.0f * clipFn (gain1));
            // A quiet note's span (+-0.1): the knee shows, and SUSTAIN visibly squares it off.
            curve (g, top, [&] (float x01) { return clipFn (12.0f * clipFn (gain1 * (x01 * 2.0f - 1.0f) * 0.1f)) / norm; }, accent, -1.0f, 1.0f, false);
            drawText (g, "TONE STACK", { bottom.getX(), bottom.getY() - 20.0f, 200.0f, 13.0f }, Fonts::jost (8.5f, true, 0.16f), dimText,
                      juce::Justification::centredLeft);
            curve (g, bottom, [&] (float x) {
                const float f = 20.0f * std::pow (1000.0f, x);
                const std::complex<float> s (0.0f, f);
                const auto lo = 1.0f / (1.0f + s / 410.0f);
                const auto hi = (s / 1850.0f) / (1.0f + s / 1850.0f);
                return juce::Decibels::gainToDecibels (std::abs (lo * (1.0f - tone) + hi * tone * 1.6f), -60.0f);
            }, t.screenText.withAlpha (0.75f), -30.0f, 6.0f, true);
            freqAxis (g, bottom);
            break;
        }
    }
    if (! on)
        drawText (g, "OFF", { r.getX() + 16.0f, r.getBottom() - 26.0f, 48.0f, 14.0f }, Fonts::jost (9.0f, true, 0.2f), dimText,
                  juce::Justification::centredLeft);
    drawScreenGlass (g, r, 10.0f);
}

} // namespace augur5::spatial
