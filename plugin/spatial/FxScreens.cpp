#include "Pages.h"
#include "KnobArt.h"

#include "../Parameters.h"
#include "Engine/SynthParams.h"

#include <algorithm>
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
    constexpr float corner = knobart::keyCorner;
    if (lift.value > 0.01f)
        drawSoftShadow (g, r, corner, 0.2f * lift.value, 6.0f * lift.value, 10.0f * lift.value);
    const auto face = drawKeyFace (g, r, accent, 0.0f, 0.0f, hover.value); // a modelled key, never down

    // Selected: a lit edge and a bar of light along the bottom, both on the unit's top.
    if (light.value > 0.01f)
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path shape;
        shape.addRoundedRectangle (face, corner);
        g.reduceClipRegion (shape);
        g.setColour (accent.withAlpha ((t.dark ? 0.16f : 0.09f) * light.value));
        g.fillRect (face);
        const juce::Rectangle<float> bar (face.getX() + 14.0f, face.getBottom() - 5.0f, face.getWidth() - 28.0f, 3.0f);
        drawGlow (g, bar.getCentre(), 26.0f, accent, (t.dark ? 0.7f : 0.45f) * light.value);
        g.setColour (accent.withAlpha (light.value));
        g.fillRoundedRectangle (bar, 1.5f);
        g.setColour (accent.withAlpha (0.9f * light.value));
        g.drawRoundedRectangle (face.reduced (0.8f), corner, 1.6f);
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
// FxScreen: each effect as a scene in depth (D-067). A camera looks over the screen's floor toward a horizon: x runs
// across (-1 .. 1 at the front edge), z into the distance (0 at the front, 1 at the back), y up (1 = the scene's rise
// at the front). Lines thin and fade with distance; rows drawn back to front hide what stands behind them.

namespace
{
struct Camera
{
    juce::Rectangle<float> plot;
    float horizonY, frontY, rise, depth;
    explicit Camera (juce::Rectangle<float> p, float horizonAt = 0.1f, float riseFraction = 0.6f, float d = 2.4f)
        : plot (p), horizonY (p.getY() + p.getHeight() * horizonAt), frontY (p.getBottom()), rise (p.getHeight() * riseFraction), depth (d)
    {
    }
    float scale (float z) const noexcept { return 1.0f / (1.0f + depth * z); }
    juce::Point<float> at (float x, float y, float z) const noexcept
    {
        const float s = scale (z);
        return { plot.getCentreX() + x * plot.getWidth() * 0.5f * s, horizonY + (frontY - horizonY) * s - y * rise * s };
    }
    // 1 at the front, 0.2 at the back.
    float fade (float z) const noexcept
    {
        const float back = scale (1.0f);
        return 0.2f + 0.8f * (scale (z) - back) / (1.0f - back);
    }
};

float smooth01 (float e0, float e1, float x)
{
    const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

// The floor: lines across at even depths and lines running to the vanishing point, fading with distance; a glow
// along the horizon in the effect's colour.
void drawFloor (juce::Graphics& g, const Camera& cam, juce::Colour accent, juce::Colour grid)
{
    const auto& t = theme();
    const float hy = cam.at (0.0f, 0.0f, 1.0f).y;
    g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.0f), 0.0f, hy - 46.0f, accent.withAlpha (t.neon ? 0.3f : 0.18f), 0.0f, hy, false));
    g.fillRect (juce::Rectangle<float> (cam.plot.getX() - 30.0f, hy - 46.0f, cam.plot.getWidth() + 60.0f, 46.0f));
    g.setGradientFill (juce::ColourGradient (accent.withAlpha (t.neon ? 0.22f : 0.12f), 0.0f, hy, accent.withAlpha (0.0f), 0.0f, hy + 60.0f, false));
    g.fillRect (juce::Rectangle<float> (cam.plot.getX() - 30.0f, hy, cam.plot.getWidth() + 60.0f, 60.0f));
    for (int i = 0; i <= 10; ++i)
    {
        const float z = static_cast<float> (i) / 10.0f;
        g.setColour (grid.withAlpha (0.55f * cam.fade (z)));
        g.drawLine ({ cam.at (-1.35f, 0.0f, z), cam.at (1.35f, 0.0f, z) }, 0.5f + 0.6f * cam.fade (z));
    }
    for (int i = -6; i <= 6; ++i)
    {
        const float x = static_cast<float> (i) * 0.25f;
        for (int b = 0; b < 4; ++b) // in bands, each fainter than the one before
        {
            const float z0 = static_cast<float> (b) / 4.0f, z1 = static_cast<float> (b + 1) / 4.0f;
            g.setColour (grid.withAlpha (0.5f * cam.fade (0.5f * (z0 + z1))));
            g.drawLine ({ cam.at (x, 0.0f, z0), cam.at (x, 0.0f, z1) }, 0.8f);
        }
    }
    g.setColour (accent.withAlpha (t.neon ? 0.7f : 0.45f));
    g.fillRect (juce::Rectangle<float> (cam.plot.getX() - 30.0f, hy - 0.5f, cam.plot.getWidth() + 60.0f, 1.0f));
}

// Rows of a surface, back to front: each the curve y(x) at its depth; the area under it, filled with the screen's own
// glass, hides the rows behind (hidden lines). The front row is lit, with a glow and a gradient beneath.
void drawRows (juce::Graphics& g, const Camera& cam, juce::Rectangle<float> screen, int rows, const std::function<float (int, float)>& height,
               juce::Colour accent, int litRow = 0, int points = 110)
{
    const auto& t = theme();
    const juce::ColourGradient glass (t.screenTop, 0.0f, screen.getY(), t.screenBottom, 0.0f, screen.getBottom(), false);
    for (int k = rows - 1; k >= 0; --k)
    {
        const float z = rows > 1 ? static_cast<float> (k) / static_cast<float> (rows - 1) : 0.0f;
        juce::Path line;
        for (int i = 0; i <= points; ++i)
        {
            const float x = -1.0f + 2.0f * static_cast<float> (i) / static_cast<float> (points);
            const auto pt = cam.at (x, juce::jlimit (0.0f, 1.25f, height (k, x)), z);
            if (i == 0)
                line.startNewSubPath (pt);
            else
                line.lineTo (pt);
        }
        juce::Path area (line);
        area.lineTo (cam.at (1.0f, 0.0f, z));
        area.lineTo (cam.at (-1.0f, 0.0f, z));
        area.closeSubPath();
        g.setGradientFill (glass);
        g.fillPath (area);
        const float f = cam.fade (z);
        if (k == litRow)
        {
            const auto top = line.getBounds();
            g.setGradientFill (juce::ColourGradient (accent.withAlpha (0.3f), 0.0f, top.getY(), accent.withAlpha (0.02f), 0.0f, cam.frontY, false));
            g.fillPath (area);
            strokeLight (g, line, accent, 1.9f);
        }
        else
        {
            g.setColour (accent.withAlpha (0.14f + 0.6f * f));
            g.strokePath (line, juce::PathStrokeType (0.6f + 0.9f * f));
        }
    }
}

// A polyline in depth (points with their own z), drawn in bands that fade toward the back.
void drawDepthLine (juce::Graphics& g, const Camera& cam, const std::vector<juce::Point<float>>& xy, const std::vector<float>& zs, juce::Colour c,
                    float width)
{
    constexpr int bands = 5;
    const auto bandOf = [] (float z) { return juce::jlimit (0, bands - 1, static_cast<int> (z * static_cast<float> (bands))); };
    for (int b = 0; b < bands; ++b)
    {
        juce::Path p;
        bool open = false;
        float zSum = 0.0f;
        int count = 0;
        for (size_t i = 0; i < xy.size(); ++i)
        {
            // A point belongs to the band of its segment's start, so the bands join without a gap.
            const bool mine = bandOf (zs[i]) == b || (i > 0 && bandOf (zs[i - 1]) == b);
            if (! mine)
            {
                open = false;
                continue;
            }
            const auto pt = cam.at (xy[i].x, xy[i].y, zs[i]);
            if (open)
                p.lineTo (pt);
            else
                p.startNewSubPath (pt);
            open = true;
            zSum += zs[i];
            ++count;
        }
        if (count < 2)
            continue;
        const float f = cam.fade (zSum / static_cast<float> (count));
        g.setColour (c.withAlpha (0.16f * f));
        g.strokePath (p, juce::PathStrokeType ((width + 3.5f) * (0.5f + 0.5f * f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (c.withAlpha (0.25f + 0.75f * f));
        g.strokePath (p, juce::PathStrokeType (width * (0.45f + 0.55f * f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

// A bead of light at a point of the scene.
void drawBead (juce::Graphics& g, const Camera& cam, float x, float y, float z, juce::Colour c, float size, float alpha)
{
    const auto pt = cam.at (x, y, z);
    const float s = cam.scale (z);
    drawGlow (g, pt, size * 3.2f * s, c, 0.7f * alpha);
    g.setColour (c.withAlpha (alpha));
    g.fillEllipse (juce::Rectangle<float> (size * 2.0f * s, size * 2.0f * s).withCentre (pt));
    g.setColour (juce::Colours::white.withAlpha (0.85f * alpha));
    g.fillEllipse (juce::Rectangle<float> (size * 0.8f * s, size * 0.8f * s).withCentre (pt));
}

// The frequency axis along the front edge (20 Hz .. 20 kHz across).
void frontHz (juce::Graphics& g, const Camera& cam)
{
    const auto& t = theme();
    for (const auto& [f, text] : { std::pair { 100.0f, "100 Hz" }, std::pair { 1000.0f, "1 kHz" }, std::pair { 10000.0f, "10 kHz" } })
    {
        const auto pt = cam.at (-1.0f + 2.0f * std::log10 (f / 20.0f) / 3.0f, 0.0f, 0.0f);
        g.setColour (t.screenCaption.withAlpha (0.8f));
        g.fillRect (pt.x - 0.5f, pt.y + 1.0f, 1.0f, 4.0f);
        drawText (g, text, { pt.x - 30.0f, pt.y + 6.0f, 60.0f, 12.0f }, Fonts::mono (8.0f), t.screenCaption, juce::Justification::centred);
    }
}

float hzAt (float x) { return 20.0f * std::pow (1000.0f, 0.5f * (x + 1.0f)); } // x -1 .. 1 across 20 Hz .. 20 kHz
} // namespace

FxScreen::FxScreen (APVTS& s, FxLive& l) : state (s), live (l) { setInterceptsMouseClicks (false, false); }

void FxScreen::setEffect (int fxId)
{
    id = juce::jlimit (0, fx::count - 1, fxId);
    shownInputs.clear();
    historyFilled = 0;
    body.image = {}; // the floor's glow is in the effect's colour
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

float FxScreen::trackedValue() const
{
    const bool on = raw (fx::onParam (id)) > 0.5f;
    switch (id)
    {
        case 2: // the phaser's sweep while it runs, its MANUAL centre while it is off
        {
            const float sweep = on && live.phaserHz ? live.phaserHz() : 0.0f;
            return sweep >= 20.0f ? sweep : raw (P::fx_phaser_center);
        }
        case 3: // the flanger's delay while it runs, MANUAL while it is off
        {
            const float ms = on && live.flangerMs ? live.flangerMs() : 0.0f;
            return ms > 0.01f ? ms : raw (P::fx_flanger_manual);
        }
        case 7: return gainReduction;
        default: return 0.0f;
    }
}

void FxScreen::animate (float dt)
{
    const bool on = raw (fx::onParam (id)) > 0.5f;
    const bool moving = on && ! reducedMotion; // every scene moves while its effect runs
    if (moving)
        clock += dt;
    if (id == 7 && live.compGainReduction)
        gainReduction += 0.3f * (live.compGainReduction() - gainReduction);
    if (id == 2 || id == 3 || id == 7)
    {
        // The recent past rolls back into the scene while the effect runs; otherwise every row shows the present.
        const float now = trackedValue();
        if (moving && historyFilled > 0)
        {
            std::copy_backward (history.begin(), history.end() - 1, history.end());
            history[0] = now;
            historyFilled = juce::jmin (historySize, historyFilled + 1);
        }
        else
        {
            history.fill (now);
            historyFilled = historySize;
        }
    }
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

void FxScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "fx screen");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto plot = juce::Rectangle<float> (r.getX() + 30.0f, r.getY() + 50.0f, r.getWidth() - 60.0f, r.getHeight() - 86.0f);
    const auto accent = emissive (fx::accent (id));
    const Camera cam (plot);
    body.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 10.0f);
        juce::Graphics::ScopedSaveState clipCache (cg);
        cg.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        drawFloor (cg, cam, accent, t.screenGrid.brighter (0.6f));
    });

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
    const bool on = raw (fx::onParam (id)) > 0.5f;
    const auto dimText = t.screenCaption;
    const auto lit = on ? accent : accent.withMultipliedSaturation (0.45f).withMultipliedAlpha (0.7f);
    const float twoPi = juce::MathConstants<float>::twoPi;
    const auto past = [this] (int k) { return history[static_cast<size_t> (juce::jlimit (0, juce::jmax (0, historyFilled - 1), 2 * k))]; };

    switch (id)
    {
        case 0: // DRIVE: one waveform through the curve, a gentle level at the back, the full drive in front
        {
            const int model = juce::roundToInt (raw (P::fx_drive_model));
            const float amountDb = raw (P::fx_drive_amount);
            const float bias = raw (P::fx_drive_bias);
            header (g, r, u8 ("SATURATION  (GENTLE \xe2\x86\x92 FULL)"), P::driveModels()[model] + "  +" + juce::String (amountDb, 1) + " dB");
            constexpr int rows = 16;
            const auto transfer = [model, bias] (float x, float gain, float db) {
                switch (model)
                {
                    case 0: return std::tanh (x + 0.105f * x * x * (0.5f - 0.5f * bias));
                    case 1: return (x > 0.0f ? 1.0f : 0.8f + 0.2f * (1.0f - bias)) * std::asinh (2.5f * x) / std::asinh (2.5f * gain);
                    case 2: return std::tanh (0.8f * x) * (1.0f - 0.25f * (0.5f - 0.5f * bias) * std::exp (-8.0f * x * x));
                    case 3: return std::sin (0.5f * juce::MathConstants<float>::pi * (x + 0.5f * bias));
                    default:
                    {
                        const float levels = std::exp2 (16.0f - 14.0f * juce::jlimit (0.0f, 1.0f, db / 48.0f) - 1.0f);
                        return std::round (x / gain * levels) / levels;
                    }
                }
            };
            const float phase = static_cast<float> (clock * 0.3);
            drawRows (g, cam, r, rows, [&] (int k, float x) {
                const float share = 1.0f - static_cast<float> (k) / static_cast<float> (rows - 1); // 1 in front
                const float db = amountDb * share;
                const float gain = juce::Decibels::decibelsToGain (db);
                const float in = std::sin (twoPi * (x + 1.0f + phase)) * gain;
                return 0.5f + 0.42f * juce::jlimit (-1.2f, 1.2f, transfer (in, gain, db));
            }, lit);
            break;
        }
        case 1: // CHORUS: each BBD line a helix turning with its LFO; the buckets travel toward the output in front
        {
            const int mode = juce::jlimit (0, 4, juce::roundToInt (raw (P::fx_chorus_mode)));
            const float rate = raw (P::fx_chorus_rate), depth = raw (P::fx_chorus_depth);
            header (g, r, "BBD DELAY LINES  (LIVE)", P::chorusModes()[mode]);
            const float hz[] { 0.513f, 0.863f, 9.75f, 0.25f, 0.6f };
            const int lines = mode == 4 ? 3 : 2;
            const float lanes2[] { -0.45f, 0.45f }, lanes3[] { -0.6f, 0.0f, 0.6f };
            const auto shape = [mode] (float p) {
                return mode == 3 ? juce::jlimit (-1.0f, 1.0f, 1.6f * (2.0f * std::abs (2.0f * (p - std::floor (p)) - 1.0f) - 1.0f))
                                 : std::sin (juce::MathConstants<float>::twoPi * p);
            };
            for (int l = 0; l < lines; ++l)
            {
                const float lane = lines == 3 ? lanes3[l] : lanes2[l];
                const float ph = static_cast<float> (clock * hz[mode] * rate) + (lines == 3 ? static_cast<float> (l) / 3.0f : (l == 1 ? 0.5f : 0.0f));
                const float radius = 0.1f + 0.26f * depth;
                const auto point = [&] (float z) {
                    const float p = ph - z * 1.4f;
                    return juce::Point<float> (lane + radius * shape (p), 0.36f + 0.55f * radius * shape (p + 0.25f));
                };
                std::vector<juce::Point<float>> xy;
                std::vector<float> zs;
                for (int i = 0; i <= 90; ++i)
                {
                    const float z = static_cast<float> (i) / 90.0f;
                    xy.push_back (point (z));
                    zs.push_back (z);
                }
                drawDepthLine (g, cam, xy, zs, lit, 2.4f);
                for (int b = 0; b < 16; ++b) // the buckets
                {
                    const float z = 1.0f - std::fmod (static_cast<float> (b) / 16.0f + static_cast<float> (clock * 0.25), 1.0f);
                    const auto p = point (z);
                    drawBead (g, cam, p.x, p.y, z, lit, 3.6f, (on ? 0.9f : 0.45f) * cam.fade (z));
                }
                const auto p0 = point (0.0f);
                drawBead (g, cam, p0.x, p0.y, 0.0f, lit, 5.0f, on ? 1.0f : 0.5f);
                const auto front = cam.at (lane, 0.0f, 0.0f);
                drawText (g, lines == 3 ? "BBD " + juce::String (l + 1) : (l == 0 ? juce::String ("LEFT") : juce::String ("RIGHT")),
                          { front.x - 40.0f, front.y + 6.0f, 80.0f, 13.0f }, Fonts::jost (8.5f, true, 0.12f), dimText, juce::Justification::centred);
            }
            break;
        }
        case 2: // PHASER: |H(f)| at each moment of the sweep, the present in front, the past receding
        {
            header (g, r, u8 ("RESPONSE  20 Hz \xe2\x80\x93 20 kHz"), "SWEEP " + juce::String (juce::roundToInt (past (0))) + " Hz");
            const int stages = P::phaserStages()[juce::jlimit (0, 3, juce::roundToInt (raw (P::fx_phaser_stages)))].getIntValue();
            const float mix = raw (P::fx_phaser_mix), fb = raw (P::fx_phaser_feedback);
            drawRows (g, cam, r, 18, [&] (int k, float x) {
                const float phi = -2.0f * static_cast<float> (stages) * std::atan (hzAt (x) / juce::jmax (20.0f, past (k)));
                const std::complex<float> ap = std::polar (1.0f, phi);
                const std::complex<float> shifted = ap / (1.0f - fb * ap);
                return (juce::Decibels::gainToDecibels (std::abs ((1.0f - mix) + mix * shifted), -60.0f) + 36.0f) / 48.0f;
            }, lit);
            frontHz (g, cam);
            break;
        }
        case 3: // FLANGER: the comb at each moment of its sweep
        {
            header (g, r, "COMB FILTER", "DELAY " + juce::String (past (0), 2) + " ms");
            const float mix = raw (P::fx_flanger_mix), fb = raw (P::fx_flanger_feedback);
            const bool tz = raw (P::fx_flanger_tz) > 0.5f;
            drawRows (g, cam, r, 18, [&] (int k, float x) {
                const std::complex<float> z = std::polar (1.0f, -juce::MathConstants<float>::twoPi * hzAt (x) * past (k) * 0.001f);
                const std::complex<float> wet = z / (1.0f - fb * z);
                return (juce::Decibels::gainToDecibels (std::abs ((1.0f - 0.5f * mix) + 0.5f * mix * (tz ? -wet : wet)), -60.0f) + 36.0f) / 48.0f;
            }, lit);
            frontHz (g, cam);
            break;
        }
        case 4: // DELAY: the repeats as columns of light down a corridor of time, a pulse running through them
        {
            const bool sync = raw (P::delay_sync) > 0.5f;
            const bool ping = raw (P::delay_pingpong) > 0.5f;
            const double beats = augur::delaySyncBeats[static_cast<size_t> (juce::jlimit (0, 11, juce::roundToInt (raw (P::delay_div))))];
            const double bpm = live.tempo ? juce::jmax (20.0, live.tempo()) : 120.0;
            const float seconds = sync ? static_cast<float> (beats * 60.0 / bpm) : raw (P::delay_time);
            const float fb = raw (P::delay_fb), mix = raw (P::delay_mix);
            header (g, r, ping ? juce::String ("REPEATS  (PING-PONG)") : juce::String ("REPEATS"), juce::String (juce::roundToInt (seconds * 1000.0f)) + " ms");
            const float window = juce::jmax (0.5f, seconds * 8.5f);
            const float pulse = static_cast<float> (std::fmod (clock / window, 1.0));
            struct Column
            {
                float z, amp, x;
                bool dry;
            };
            // The corridor runs from the front left to the back right, so no repeat hides behind another.
            const auto pathX = [] (float z) { return -0.62f + 1.2f * z; };
            std::vector<Column> columns { { 0.03f, 1.0f - 0.5f * mix, pathX (0.03f), true } };
            float amp = mix;
            for (int n = 1; n < 24; ++n)
            {
                const float time = seconds * static_cast<float> (n);
                if (time > window || amp < 0.01f)
                    break;
                const float z = 0.03f + 0.95f * time / window;
                columns.push_back ({ z, amp, pathX (z) + (ping ? (n % 2 == 1 ? -0.2f : 0.2f) : 0.0f), false });
                amp *= fb;
            }
            {
                std::vector<juce::Point<float>> track;
                std::vector<float> zs;
                for (int i = 0; i <= 40; ++i)
                {
                    const float z = static_cast<float> (i) / 40.0f;
                    track.push_back ({ pathX (z), 0.0f });
                    zs.push_back (z);
                }
                drawDepthLine (g, cam, track, zs, lit.withMultipliedAlpha (0.5f), 1.0f);
            }
            if (on) // the pulse, crossing the corridor
            {
                const float x = pathX (pulse);
                g.setColour (lit.withAlpha (0.6f * cam.fade (pulse)));
                g.drawLine ({ cam.at (x - 0.35f, 0.0f, pulse), cam.at (x + 0.35f, 0.0f, pulse) }, 2.0f * cam.fade (pulse) + 0.5f);
            }
            for (auto it = columns.rbegin(); it != columns.rend(); ++it)
            {
                const auto& c = *it;
                const float f = cam.fade (c.z), s = cam.scale (c.z);
                const float hit = on ? juce::jmax (0.0f, 1.0f - std::abs (pulse - c.z) * 18.0f) : 0.0f;
                const auto colour = c.dry ? t.screenText : lit;
                // Heights in dB (40 dB tall), so the whole series of repeats reads, not just the first.
                const float height = 0.95f * juce::jlimit (0.04f, 1.0f, (juce::Decibels::gainToDecibels (c.amp, -60.0f) + 40.0f) / 40.0f);
                const auto base = cam.at (c.x, 0.0f, c.z), top = cam.at (c.x, height, c.z);
                {
                    juce::Graphics::ScopedSaveState floor (g); // its reflection, on the floor only
                    g.reduceClipRegion (juce::Rectangle<float> (cam.plot.getX() - 30.0f, cam.plot.getY(), cam.plot.getWidth() + 60.0f,
                                                                cam.frontY - cam.plot.getY()).toNearestInt());
                    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.22f * f), 0.0f, base.y, colour.withAlpha (0.0f), 0.0f,
                                                             base.y + (base.y - top.y) * 0.4f, false));
                    g.fillRoundedRectangle (juce::Rectangle<float> (base.x - 5.0f * s, base.y, 10.0f * s, (base.y - top.y) * 0.4f), 3.0f * s);
                }
                juce::Path column;
                column.startNewSubPath (base);
                column.lineTo (top);
                g.setColour (colour.withAlpha ((0.22f + 0.25f * hit) * f));
                g.strokePath (column, juce::PathStrokeType (14.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (colour.withAlpha ((0.65f + 0.35f * hit) * f));
                g.strokePath (column, juce::PathStrokeType (5.0f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                g.setColour (juce::Colours::white.withAlpha ((0.35f + 0.5f * hit) * f));
                g.strokePath (column, juce::PathStrokeType (1.4f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
                drawGlow (g, top, (16.0f + 12.0f * hit) * s, colour, (0.6f + 0.4f * hit) * f);
            }
            if (ping)
                for (const float x : { -0.2f, 0.2f })
                {
                    const auto front = cam.at (pathX (0.0f) + x + 0.12f, 0.0f, 0.0f);
                    drawText (g, x < 0.0f ? "L" : "R", { front.x - 10.0f, front.y + 6.0f, 20.0f, 13.0f }, Fonts::mono (9.0f), dimText,
                              juce::Justification::centred);
                }
            break;
        }
        case 5: // TAPE ECHO: the loop of tape in depth, its heads, the spring tank's coil in front
        {
            const int mode = juce::jlimit (0, 11, juce::roundToInt (raw (P::fx_echo_mode)));
            // The motor's head 1 while the echo runs (it glides); REPEAT RATE itself while it is off.
            const float liveHead = on && live.echoHeadMs ? live.echoHeadMs() : 0.0f;
            const float head = liveHead >= 20.0f ? liveHead : raw (P::fx_echo_time);
            const bool spring = mode >= 4 && raw (P::fx_echo_spring) > 0.001f;
            header (g, r, "TAPE LOOP  (MODE " + juce::String (mode + 1) + ")", P::echoModes()[mode].fromFirstOccurrenceOf (" ", false, false).trim());
            constexpr float zc = 0.5f, rz = 0.28f, rx = 0.84f;
            const auto loopAt = [&] (float theta, float y) { return cam.at (rx * std::cos (theta), y, zc + rz * std::sin (theta)); };
            juce::Path upper, lower;
            for (int i = 0; i <= 96; ++i)
            {
                const float th = twoPi * static_cast<float> (i) / 96.0f;
                const auto a = loopAt (th, 0.3f), b = loopAt (th, 0.16f);
                if (i == 0)
                {
                    upper.startNewSubPath (a);
                    lower.startNewSubPath (b);
                }
                else
                {
                    upper.lineTo (a);
                    lower.lineTo (b);
                }
            }
            g.setColour (lit.withAlpha (0.07f));
            g.fillPath (upper);
            g.setColour (lit.withAlpha (0.35f));
            g.strokePath (lower, juce::PathStrokeType (1.0f));
            strokeLight (g, upper, lit.withAlpha (on ? 0.9f : 0.6f), 1.4f);
            const float spin = static_cast<float> (std::fmod (clock * 177.0 / juce::jmax (25.0f, head), 1.0));
            for (int k = 0; k < 30; ++k) // the oxide running round
            {
                const float th = twoPi * std::fmod (spin + static_cast<float> (k) / 30.0f, 1.0f);
                const float z = zc + rz * std::sin (th);
                const float s = cam.scale (z);
                g.setColour (t.screenText.withAlpha (0.65f * cam.fade (z)));
                g.fillEllipse (juce::Rectangle<float> (4.0f * s, 4.0f * s).withCentre (loopAt (th, 0.3f)));
            }
            // The heads along the near side of the loop.
            const float ratios[] { 1.0f, 1.90f, 2.75f };
            const auto headAt = [&] (float x, const juce::String& text, bool used, const juce::String& under) {
                const float th = -std::acos (juce::jlimit (-1.0f, 1.0f, x / rx)); // the near side
                const float s = cam.scale (zc + rz * std::sin (th));
                const auto top = loopAt (th, 0.44f), bottom = loopAt (th, 0.08f);
                if (used)
                    drawGlow (g, { top.x, (top.y + bottom.y) * 0.5f }, 22.0f * s, lit, 0.9f);
                g.setColour (used ? lit : t.screenGrid.brighter (0.6f));
                g.fillRoundedRectangle (juce::Rectangle<float> (top.x - 7.0f * s, top.y, 14.0f * s, bottom.y - top.y), 2.5f * s);
                g.setColour (juce::Colours::white.withAlpha (used ? 0.5f : 0.15f));
                g.fillRect (juce::Rectangle<float> (top.x - 7.0f * s, top.y, 14.0f * s, 1.5f));
                drawText (g, text, { top.x - 28.0f, top.y - 17.0f, 56.0f, 13.0f }, Fonts::jost (9.0f, true, 0.1f), used ? t.screenText : dimText,
                          juce::Justification::centred);
                if (under.isNotEmpty())
                    drawText (g, under, { bottom.x - 36.0f, bottom.y + 5.0f, 72.0f, 13.0f }, Fonts::mono (8.5f), used ? lit : dimText,
                              juce::Justification::centred);
            };
            headAt (-0.62f, "REC", true, {});
            for (int h = 0; h < 3; ++h)
                headAt (-0.62f + 0.42f * ratios[h], "H" + juce::String (h + 1), (echoHeadMask[mode] >> h & 1) != 0,
                        juce::String (juce::roundToInt (head * ratios[h])) + " ms");
            // The spring tank: a coil in front, shaking while it rings.
            std::vector<juce::Point<float>> coil;
            std::vector<float> zs;
            const float wobble = spring ? 0.014f * std::sin (static_cast<float> (clock) * 9.0f) : 0.0f;
            for (int i = 0; i <= 320; ++i)
            {
                const float u = static_cast<float> (i) / 320.0f;
                const float phi = u * twoPi * 16.0f;
                const float rr = 0.07f + wobble * std::sin (u * 9.0f);
                coil.push_back ({ -0.6f + 1.2f * u, 0.1f + rr * std::cos (phi) });
                zs.push_back (0.04f + 0.035f * (1.0f + std::sin (phi)));
            }
            drawDepthLine (g, cam, coil, zs, spring ? lit : dimText.withAlpha (0.7f), 1.1f);
            const auto label = cam.at (0.0f, 0.0f, 0.0f);
            drawText (g, spring ? "SPRING  " + juce::String (juce::roundToInt (raw (P::fx_echo_spring) * 100.0f)) + " %" : juce::String ("SPRING OFF"),
                      { label.x - 80.0f, label.y + 6.0f, 160.0f, 13.0f }, Fonts::jost (8.5f, true, 0.14f), dimText, juce::Justification::centred);
            break;
        }
        case 6: // REVERB: the decay as a landscape: frequency across, time into the distance
        {
            const float decay = raw (P::fx_reverb_decay), damp = raw (P::fx_reverb_damp), lowCut = raw (P::fx_reverb_lowcut);
            const bool freeze = raw (P::fx_reverb_freeze) > 0.5f;
            const int type = juce::jlimit (0, 4, juce::roundToInt (raw (P::fx_reverb_type)));
            const float window = juce::jmax (1.5f, decay * 1.15f);
            header (g, r, freeze ? juce::String ("FROZEN") : P::reverbTypes()[type] + "  (DECAY OVER TIME)", "0 - " + juce::String (window, 1) + " s");
            constexpr int rows = 20;
            const auto level = [&] (float time, float x) { // time: 0 at the back (the hit), the window in front
                const float f = hzAt (x);
                const float start = juce::jmax (-30.0f, -12.0f * std::log2 (juce::jmax (1.0f, lowCut / f))); // under the low cut
                if (freeze)
                    return start;
                const float rt = decay * (1.0f - 0.85f * damp * smooth01 (3.0f, 4.0f, std::log10 (f))); // the highs die first
                return juce::jmax (-60.0f, start - 60.0f * (window - time) / juce::jmax (0.05f, rt));
            };
            // The hit at the back, its tail coming toward the viewer: every row stands above the ones in front of it.
            drawRows (g, cam, r, rows, [&] (int k, float x) {
                return (level (window * static_cast<float> (k) / static_cast<float> (rows - 1), x) + 60.0f) / 60.0f * 0.85f;
            }, lit, rows - 1);
            if (on && ! freeze) // a sweep of light along the time it takes
            {
                const float z = 1.0f - static_cast<float> (std::fmod (clock / window, 1.0)); // from the hit toward the viewer
                juce::Path scan;
                for (int i = 0; i <= 80; ++i)
                {
                    const float x = -1.0f + 2.0f * static_cast<float> (i) / 80.0f;
                    const auto pt = cam.at (x, (level (window * z, x) + 60.0f) / 60.0f * 0.85f + 0.01f, z);
                    if (i == 0)
                        scan.startNewSubPath (pt);
                    else
                        scan.lineTo (pt);
                }
                strokeLight (g, scan, juce::Colours::white.withAlpha (0.55f * cam.fade (z)), 1.2f);
            }
            frontHz (g, cam);
            break;
        }
        case 7: // BUS COMP: the gain reduction of the last moments as columns receding, the present in front
        {
            header (g, r, "GAIN REDUCTION", (gainReduction >= 0.05f ? "-" + juce::String (gainReduction, 1) : juce::String ("0.0")) + " dB");
            for (int db = 0; db <= 20; db += 5) // the scale, beside the front column
            {
                const float y = static_cast<float> (db) / 20.0f * 0.95f;
                const auto a = cam.at (0.66f, y, 0.0f), b = cam.at (0.56f, y, 0.0f);
                g.setColour (dimText.withAlpha (0.8f));
                g.drawLine ({ a, b }, 1.0f);
                drawText (g, juce::String (db), { a.x + 4.0f, a.y - 6.5f, 30.0f, 13.0f }, Fonts::mono (8.5f), dimText, juce::Justification::centredLeft);
            }
            constexpr int columns = historySize / 2; // every other frame, with room between them
            for (int k = columns - 1; k >= 0; --k)
            {
                const float z = static_cast<float> (k) / static_cast<float> (columns - 1);
                const float gr = juce::jlimit (0.0f, 20.0f, past (k));
                const float h = juce::jmax (0.004f, gr / 20.0f * 0.95f);
                const float f = cam.fade (z);
                const float x = 0.42f - 1.05f * z; // the present in front on the right, the past receding to the left
                const auto bl = cam.at (x - 0.06f, 0.0f, z), tr = cam.at (x + 0.06f, h, z);
                const juce::Rectangle<float> face (bl.x, tr.y, tr.x - bl.x, bl.y - tr.y);
                g.setColour (lit.withAlpha (k == 0 ? 0.55f : 0.12f + 0.3f * f));
                g.fillRect (face);
                g.setColour (lit.withAlpha (k == 0 ? 1.0f : 0.25f + 0.55f * f));
                g.fillRect (face.withHeight (juce::jmin (face.getHeight(), 2.0f * cam.scale (z) + 0.5f)));
                g.setColour (lit.withAlpha (0.08f * f)); // the reflection
                g.fillRect (face.withY (bl.y).withHeight (face.getHeight() * 0.3f));
                if (k == 0)
                    drawGlow (g, { face.getCentreX(), face.getY() }, 26.0f, lit, gr > 0.05f ? 0.9f : 0.3f);
            }
            break;
        }
        default: // FUZZ: panes of glass in depth: the note, each clipping stage, the tone stack in front
        {
            const float sustain = raw (P::fuzz_sustain), tone = raw (P::fuzz_tone);
            header (g, r, u8 ("IN \xe2\x86\x92 STAGE 1 \xe2\x86\x92 STAGE 2 \xe2\x86\x92 TONE"), "TONE " + juce::String (juce::roundToInt (tone * 100.0f)) + " %");
            const float gain1 = 2.0f * std::exp2 (sustain * 6.6f);
            const auto clipFn = [] (float x) { return x / std::sqrt (1.0f + x * x); };
            const float norm = clipFn (12.0f * clipFn (gain1));
            const float phase = static_cast<float> (clock * 0.3);
            const char* names[] { "TONE", "STAGE 2", "STAGE 1", "IN" };
            for (int pane = 3; pane >= 0; --pane) // back to front: IN at the back, TONE in front
            {
                const float z = 0.04f + 0.22f * static_cast<float> (pane);
                const float cx = -0.56f + 0.5f * static_cast<float> (pane);
                const float f = cam.fade (z);
                const auto p00 = cam.at (cx - 0.42f, 0.04f, z), p11 = cam.at (cx + 0.42f, 1.0f, z);
                const juce::Rectangle<float> frame (p00.x, p11.y, p11.x - p00.x, p00.y - p11.y);
                g.setColour (t.screenTop.withAlpha (0.82f));
                g.fillRoundedRectangle (frame, 4.0f);
                g.setColour (lit.withAlpha (0.05f + 0.06f * f));
                g.fillRoundedRectangle (frame, 4.0f);
                g.setColour (lit.withAlpha (0.25f + 0.5f * f));
                g.drawRoundedRectangle (frame, 4.0f, 0.8f + 0.6f * f);
                // Each pane's name at its top right: the part the pane in front of it leaves in sight.
                drawText (g, names[pane], { frame.getRight() - 78.0f, frame.getY() + 5.0f, 70.0f, 12.0f }, Fonts::jost (8.0f, true, 0.14f),
                          pane == 0 ? t.screenText : dimText, juce::Justification::centredRight);
                const auto inner = frame.reduced (8.0f, 0.0f).withTrimmedTop (20.0f).withTrimmedBottom (8.0f);
                juce::Path wave;
                for (int i = 0; i <= 120; ++i)
                {
                    const float u = static_cast<float> (i) / 120.0f;
                    float y = 0.0f;
                    if (pane == 0)
                    {
                        const std::complex<float> sj (0.0f, 20.0f * std::pow (1000.0f, u));
                        const auto lo = 1.0f / (1.0f + sj / 410.0f);
                        const auto hi = (sj / 1850.0f) / (1.0f + sj / 1850.0f);
                        y = juce::jlimit (-1.0f, 1.0f, (juce::Decibels::gainToDecibels (std::abs (lo * (1.0f - tone) + hi * tone * 1.6f), -60.0f) + 12.0f) / 18.0f);
                    }
                    else
                    {
                        const float in = std::sin (twoPi * (2.0f * u + phase)) * 0.1f; // a quiet note: the knee shows
                        y = pane == 3 ? in * 9.0f : (pane == 2 ? clipFn (gain1 * in) : clipFn (12.0f * clipFn (gain1 * in)) / norm);
                    }
                    const juce::Point<float> pt (inner.getX() + u * inner.getWidth(), inner.getCentreY() - 0.42f * y * inner.getHeight());
                    if (i == 0)
                        wave.startNewSubPath (pt);
                    else
                        wave.lineTo (pt);
                }
                if (pane == 0)
                    strokeLight (g, wave, lit, 1.7f);
                else
                {
                    g.setColour ((pane == 3 ? t.screenText : lit).withAlpha (0.35f + 0.55f * f));
                    g.strokePath (wave, juce::PathStrokeType (0.9f + 0.8f * f));
                }
            }
            break;
        }
    }
    if (! on)
        drawText (g, "OFF", { r.getX() + 16.0f, r.getBottom() - 26.0f, 48.0f, 14.0f }, Fonts::jost (9.0f, true, 0.2f), dimText,
                  juce::Justification::centredLeft);
    drawScreenGlass (g, r, 10.0f);
}

} // namespace augur5::spatial
