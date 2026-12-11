#include "Pages.h"

#include <cmath>

// The AUGURY page: the morph field, the corners and OMEN.
namespace augur5::spatial
{

namespace
{
const char* const cornerLetters[AuguryModel::numCorners] { "A", "B", "C", "D" };
const char* const cornerPlaces[AuguryModel::numCorners] { "TOP LEFT", "TOP RIGHT", "BOTTOM LEFT", "BOTTOM RIGHT" };

// The corners' colours by role (they follow the theme).
juce::Colour cornerColour (int c)
{
    const auto& t = theme();
    switch (c)
    {
        case 0: return t.orange;
        case 1: return t.cobalt;
        case 2: return t.teal;
        default: return t.violet;
    }
}

juce::Path birdPath (float s, float beat)
{
    juce::Path bird;
    const float tip = s * 0.5f * beat;
    bird.startNewSubPath (-s, tip);
    bird.quadraticTo (-s * 0.45f, -s * 0.3f - tip * 0.3f, 0.0f, s * 0.15f);
    bird.quadraticTo (s * 0.45f, -s * 0.3f - tip * 0.3f, s, tip);
    return bird;
}

// A corner's badge: a dark disc with its letter, ringed with light when the corner holds a sound.
void drawBadge (juce::Graphics& g, juce::Rectangle<float> b, int c, bool filled, bool onScreen)
{
    const auto& t = theme();
    const auto colour = cornerColour (c);
    if (filled)
        drawGlow (g, b.getCentre(), b.getWidth() * 0.9f, colour, t.dark || onScreen ? 0.75f : 0.4f);
    g.setColour (onScreen ? t.screenTop : t.well);
    g.fillEllipse (b);
    g.setColour (filled ? (onScreen || t.dark ? emissive (colour) : colour) : (onScreen ? t.screenGrid.brighter (0.4f) : t.wellEdge.darker (0.2f)));
    g.drawEllipse (b.reduced (0.8f), filled ? 1.8f : 1.0f);
    const auto ink = filled ? (onScreen || t.dark ? emissive (colour) : colour.darker (0.3f)) : (onScreen ? t.screenCaption : t.caption);
    drawText (g, cornerLetters[c], b, Fonts::jost (b.getHeight() * 0.42f, true), ink, juce::Justification::centred);
}
} // namespace

//==============================================================================
// MorphField: the augur's patch of ground seen in depth (D-068). A and B on the far side, C and D in front; the
// ground in mild perspective (the far edge 1 / (1 + tilt) of the near one), a lit grid, the sky glowing beyond it.
// Each corner that holds a sound raises a beacon as tall as its share of the blend, and a thread of light runs
// from the bird to it. The hand moves the bird to the point of the ground under it (the inverse of the projection).

namespace
{
constexpr float tilt = 0.35f;
} // namespace

MorphField::MorphField (AuguryModel& m) : model (m)
{
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    setTooltip ("Drag the bird: the corner sounds blend by their distance; switches follow the nearest corner");
}

juce::Rectangle<float> MorphField::field() const { return getLocalBounds().toFloat().reduced (58.0f, 58.0f); }

float MorphField::scaleAt (float v) const { return 1.0f / (1.0f + tilt * (1.0f - v)); }

juce::Point<float> MorphField::project (juce::Point<float> n, float height) const
{
    const auto f = field();
    const float s = scaleAt (n.y);
    const float horizon = (f.getY() * (1.0f + tilt) - f.getBottom()) / tilt; // where the ground would meet the sky
    return { f.getCentreX() + (n.x - 0.5f) * f.getWidth() * s, horizon + (f.getBottom() - horizon) * s - height * s };
}

juce::Point<float> MorphField::unproject (juce::Point<float> p) const
{
    const auto f = field();
    const float horizon = (f.getY() * (1.0f + tilt) - f.getBottom()) / tilt;
    const float s = juce::jlimit (1.0f / (1.0f + tilt), 1.0f, (p.y - horizon) / (f.getBottom() - horizon));
    const float v = 1.0f - (1.0f / s - 1.0f) / tilt;
    return { juce::jlimit (0.0f, 1.0f, 0.5f + (p.x - f.getCentreX()) / (f.getWidth() * s)), juce::jlimit (0.0f, 1.0f, v) };
}

juce::Point<float> MorphField::corner (int c) const { return project ({ c % 2 == 0 ? 0.0f : 1.0f, c < 2 ? 0.0f : 1.0f }); }
juce::Point<float> MorphField::toField (juce::Point<float> normalised) const { return project (normalised); }
juce::Point<float> MorphField::pointFor (juce::Point<float> normalised) const { return project (normalised); }

void MorphField::moveTo (juce::Point<float> p) { model.setPosition (unproject (p)); }

void MorphField::mouseDown (const juce::MouseEvent& e)
{
    model.beginMorph();
    moveTo (e.position);
    pulse = 0.0f; // a ring of light from where the bird lands
}

void MorphField::mouseDrag (const juce::MouseEvent& e) { moveTo (e.position); }
void MorphField::mouseUp (const juce::MouseEvent&) { model.endMorph(); }

void MorphField::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "morph field");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto f = field();
    const auto sky = emissive (t.violet), dawn = emissive (t.orange);

    // The screen, the sky beyond the ground, the ground and its grid, the templum's two circles (all still: cached).
    body.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 12.0f);
        juce::Graphics::ScopedSaveState clip (cg);
        cg.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        const float backY = corner (0).y;
        cg.setGradientFill (juce::ColourGradient (sky.withAlpha (0.0f), 0.0f, r.getY(), sky.withAlpha (t.neon ? 0.26f : 0.16f), 0.0f, backY, false));
        cg.fillRect (juce::Rectangle<float> (r.getX(), r.getY(), r.getWidth(), backY - r.getY()));
        cg.setGradientFill (juce::ColourGradient (dawn.withAlpha (t.neon ? 0.3f : 0.18f), r.getCentreX(), backY, dawn.withAlpha (0.0f), r.getCentreX(),
                                                  backY - 60.0f, true));
        cg.fillRect (juce::Rectangle<float> (r.getX(), backY - 60.0f, r.getWidth(), 60.0f));
        juce::Random stars (7);
        for (int i = 0; i < 46; ++i)
        {
            const float x = r.getX() + 8.0f + stars.nextFloat() * (r.getWidth() - 16.0f);
            const float y = r.getY() + 10.0f + std::pow (stars.nextFloat(), 1.4f) * (backY - r.getY() - 18.0f);
            cg.setColour (juce::Colours::white.withAlpha (0.15f + 0.35f * stars.nextFloat()));
            const float d = 0.8f + 1.1f * stars.nextFloat();
            cg.fillEllipse (x - d * 0.5f, y - d * 0.5f, d, d);
        }
        // The ground: a faint sheet, then the grid fading toward the far side.
        juce::Path ground;
        ground.startNewSubPath (corner (0));
        ground.lineTo (corner (1));
        ground.lineTo (corner (3));
        ground.lineTo (corner (2));
        ground.closeSubPath();
        cg.setGradientFill (juce::ColourGradient (sky.withAlpha (0.1f), 0.0f, backY, dawn.withAlpha (0.05f), 0.0f, f.getBottom(), false));
        cg.fillPath (ground);
        const auto grid = t.screenGrid.brighter (0.6f);
        for (int i = 0; i <= 12; ++i)
        {
            const float k = static_cast<float> (i) / 12.0f;
            const float fade = 0.3f + 0.7f * (scaleAt (k) - scaleAt (0.0f)) / (1.0f - scaleAt (0.0f));
            cg.setColour (grid.withAlpha ((i == 6 ? 0.75f : 0.4f) * fade));
            cg.drawLine ({ project ({ 0.0f, k }), project ({ 1.0f, k }) }, i == 6 ? 1.0f : 0.7f);
            for (int b = 0; b < 4; ++b) // the lines running away, in bands that fade
            {
                const float v0 = static_cast<float> (b) / 4.0f, v1 = static_cast<float> (b + 1) / 4.0f;
                const float fb = 0.3f + 0.7f * (scaleAt (0.5f * (v0 + v1)) - scaleAt (0.0f)) / (1.0f - scaleAt (0.0f));
                cg.setColour (grid.withAlpha ((i == 6 ? 0.75f : 0.4f) * fb));
                cg.drawLine ({ project ({ k, v0 }), project ({ k, v1 }) }, i == 6 ? 1.0f : 0.7f);
            }
        }
        cg.setColour (sky.withAlpha (0.55f));
        cg.strokePath (ground, juce::PathStrokeType (1.2f));
        for (const float radius : { 0.24f, 0.46f }) // the templum's circles, lying on the ground
        {
            juce::Path circle;
            for (int i = 0; i <= 96; ++i)
            {
                const float a = juce::MathConstants<float>::twoPi * static_cast<float> (i) / 96.0f;
                const auto pt = project ({ 0.5f + radius * std::cos (a), 0.5f + radius * std::sin (a) });
                if (i == 0)
                    circle.startNewSubPath (pt);
                else
                    circle.lineTo (pt);
            }
            cg.setColour (grid.withAlpha (0.45f));
            cg.strokePath (circle, juce::PathStrokeType (0.9f));
        }
    });

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
    const auto w = model.weights();
    const bool active = model.filledCount() >= 2;
    const auto bird = model.getPosition();
    const auto birdAt = project (bird);
    const float birdScale = scaleAt (bird.y);

    // Pools of light under the corners, and the threads from the bird to them.
    for (int c = 0; c < AuguryModel::numCorners; ++c)
    {
        const float weight = active && model.isFilled (c) ? w[static_cast<size_t> (c)] : 0.0f;
        if (weight <= 0.001f)
            continue;
        const auto colour = emissive (cornerColour (c));
        const float s = scaleAt (c < 2 ? 0.0f : 1.0f);
        drawGlow (g, corner (c), f.getWidth() * (0.07f + 0.2f * weight) * s, colour, 0.25f + 0.6f * weight);
        juce::Path thread;
        thread.startNewSubPath (birdAt);
        thread.lineTo (corner (c));
        g.setColour (colour.withAlpha (0.1f + 0.25f * weight));
        g.strokePath (thread, juce::PathStrokeType (2.0f + 7.0f * weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        g.setColour (colour.withAlpha (0.35f + 0.6f * weight));
        g.strokePath (thread, juce::PathStrokeType (0.8f + 1.6f * weight, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // The beacons: a column of light at each corner as tall as its share of the blend (a short stub when it holds a
    // sound but weighs nothing; none when it is empty), the badge at its foot, the name and share beside it.
    for (int c = 0; c < AuguryModel::numCorners; ++c)
    {
        const bool filled = model.isFilled (c);
        const float weight = active && filled ? w[static_cast<size_t> (c)] : 0.0f;
        const auto colour = emissive (cornerColour (c));
        const auto base = corner (c);
        const float s = scaleAt (c < 2 ? 0.0f : 1.0f);
        if (filled)
        {
            const auto top = project ({ c % 2 == 0 ? 0.0f : 1.0f, c < 2 ? 0.0f : 1.0f }, 18.0f + 150.0f * weight);
            // Solid colours only: a gradient brush built every frame costs more than the whole beacon.
            g.setColour (colour.withAlpha (0.22f));
            g.fillRoundedRectangle (juce::Rectangle<float> (base.x - 8.0f * s, top.y, 16.0f * s, base.y - top.y), 8.0f * s);
            g.setColour (colour.withAlpha (0.75f));
            g.fillRect (juce::Rectangle<float> (base.x - 2.0f * s, top.y, 4.0f * s, base.y - top.y));
            g.setColour (juce::Colours::white.withAlpha (0.7f));
            g.fillRect (juce::Rectangle<float> (base.x - 0.7f * s, top.y + 2.0f, 1.4f * s, base.y - top.y - 2.0f));
            drawGlow (g, top, (10.0f + 22.0f * weight) * s, colour, 0.35f + 0.6f * weight);
        }
        drawBadge (g, juce::Rectangle<float> (32.0f * s, 32.0f * s).withCentre (base), c, filled, true);
        // Names: beside the far corners (outside the ground), under the near ones.
        const bool left = c % 2 == 0, far = c < 2;
        juce::Rectangle<float> label;
        if (far)
            label = left ? juce::Rectangle<float> (r.getX() + 12.0f, base.y - 8.0f, base.x - 22.0f - r.getX() - 12.0f, 16.0f)
                         : juce::Rectangle<float> (base.x + 22.0f, base.y - 8.0f, r.getRight() - 12.0f - base.x - 22.0f, 16.0f);
        else
            label = { left ? base.x + 24.0f : base.x - 24.0f - 250.0f, base.y + 18.0f, 250.0f, 16.0f };
        const auto just = far ? (left ? juce::Justification::centredRight : juce::Justification::centredLeft)
                              : (left ? juce::Justification::centredLeft : juce::Justification::centredRight);
        drawText (g, filled ? model.getName (c) : juce::String ("EMPTY"), label, Fonts::jost (12.0f, filled, 0.02f), filled ? t.screenText : t.screenCaption,
                  just);
        if (filled && active)
            drawText (g, juce::String (juce::roundToInt (weight * 100.0f)) + " %", label.translated (0.0f, 17.0f), Fonts::mono (9.0f), colour, just);
    }

    // The flight's trail on the ground, then the bird: its shadow, a ring where it landed, its light.
    for (size_t i = 1; i < trail.size(); ++i)
    {
        g.setColour (t.screenText.withAlpha (0.5f * static_cast<float> (i) / static_cast<float> (trail.size())));
        g.drawLine ({ toField (trail[i - 1]), toField (trail[i]) }, 1.4f * scaleAt (trail[i].y));
    }
    g.setColour (juce::Colours::black.withAlpha (0.45f));
    g.fillEllipse (juce::Rectangle<float> (30.0f * birdScale, 10.0f * birdScale).withCentre (birdAt.translated (0.0f, 6.0f * birdScale)));
    if (pulse < 1.0f)
    {
        const float ring = (16.0f + 90.0f * pulse) * birdScale;
        g.setColour (emissive (t.orange).withAlpha (0.7f * (1.0f - pulse)));
        g.drawEllipse (juce::Rectangle<float> (ring * 2.0f, ring * 1.1f).withCentre (birdAt), 1.6f);
    }
    drawGlow (g, birdAt, 38.0f * birdScale, t.orange, 0.6f);
    g.setColour (emissive (t.orange).withAlpha (0.55f));
    g.drawEllipse (juce::Rectangle<float> (30.0f * birdScale, 30.0f * birdScale).withCentre (birdAt), 1.0f);
    g.setColour (juce::Colours::white);
    g.strokePath (birdPath (13.0f * birdScale, reducedMotion ? 0.3f : std::sin (flap)),
                  juce::PathStrokeType (1.9f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (birdAt.x, birdAt.y));

    if (! active)
        drawText (g, "Capture a sound into two or more corners, then fly the bird between them.",
                  { f.getX(), project ({ 0.5f, 0.78f }).y, f.getWidth(), 16.0f }, Fonts::jost (10.5f, false, 0.04f), t.screenCaption,
                  juce::Justification::centred);
    drawScreenGlass (g, r, 12.0f);
}

void MorphField::animate (float dt)
{
    const auto p = model.getPosition();
    bool moved = false;
    if (trail.empty() || trail.back() != p)
    {
        trail.push_back (p);
        if (trail.size() > 48)
            trail.pop_front();
        moved = true;
    }
    else if (trail.size() > 1)
    {
        trail.pop_front(); // the trail fades out while the bird rests
        moved = true;
    }
    if (model.getRevision() != shownRevision)
    {
        shownRevision = model.getRevision();
        moved = true;
    }
    if (pulse < 1.0f)
    {
        pulse = reducedMotion ? 1.0f : juce::jmin (1.0f, pulse + dt / 0.9f);
        moved = true;
    }
    if (moved || p != shownBird)
    {
        shownBird = p;
        repaint();
    }
    else if (! reducedMotion)
    {
        // Only the wings beat: repaint the bird alone.
        flap += dt * 7.5f;
        repaint (juce::Rectangle<float> (80.0f, 80.0f).withCentre (project (p)).getSmallestIntegerContainer());
    }
}

//==============================================================================
// CornerName

CornerName::CornerName (AuguryModel& m, int c) : model (m), index (c) { setInterceptsMouseClicks (false, false); }

void CornerName::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "corner " + juce::String (cornerLetters[index]));
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat();
    recordShape (r.withWidth (36.0f).withSizeKeepingCentre (36.0f, 36.0f));
    const bool filled = model.isFilled (index);
    drawBadge (g, { r.getX() + 2.0f, r.getCentreY() - 16.0f, 32.0f, 32.0f }, index, filled, false);
    drawText (g, filled ? model.getName (index) : juce::String ("EMPTY"), { r.getX() + 48.0f, r.getY() + 2.0f, r.getWidth() - 52.0f, 19.0f },
              Fonts::jost (13.0f, filled, 0.02f), filled ? t.ink : t.caption, juce::Justification::centredLeft);
    drawText (g, cornerPlaces[index], { r.getX() + 48.0f, r.getY() + 24.0f, r.getWidth() - 52.0f, 13.0f }, Fonts::jost (8.5f, true, 0.2f), t.caption,
              juce::Justification::centredLeft);
}

void CornerName::animate (float)
{
    if (model.getRevision() == shownRevision)
        return;
    shownRevision = model.getRevision();
    const bool filled = model.isFilled (index);
    for (auto* k : needsSound)
    {
        k->setEnabled (filled);
        k->setAlpha (filled ? 1.0f : 0.38f);
    }
    repaint();
}

//==============================================================================
// OmenAmount

OmenAmount::OmenAmount()
{
    shown.snap (value);
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
    setTooltip ("How far one omen moves the sound (double-click: 35 %)");
}

juce::Rectangle<float> OmenAmount::groove() const
{
    const auto r = getLocalBounds().toFloat().withTrimmedRight (readoutWidth + 10.0f);
    return r.withSizeKeepingCentre (r.getWidth(), 14.0f);
}

void OmenAmount::setValue (float v)
{
    value = juce::jlimit (0.0f, 1.0f, v);
    shown.snap (value);
    repaint();
}

void OmenAmount::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "omen amount");
    const auto& t = theme();
    const auto track = groove();
    recordShape (track);
    drawWell (g, track, 7.0f);
    const auto inner = track.reduced (3.0f);
    const float x = inner.getX() + shown.value * inner.getWidth();
    if (shown.value > 0.002f)
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path shape;
        shape.addRoundedRectangle (track.reduced (1.0f), 6.0f);
        g.reduceClipRegion (shape);
        const juce::Rectangle<float> fill (inner.getX(), inner.getY(), x - inner.getX(), inner.getHeight());
        g.setGradientFill (juce::ColourGradient (t.orange.brighter (0.25f), 0.0f, fill.getY(), t.orange, 0.0f, fill.getBottom(), false));
        g.fillRoundedRectangle (fill, 4.0f);
        drawGlow (g, { x, track.getCentreY() }, 12.0f, t.orange, t.dark ? 0.7f : 0.45f);
    }
    const juce::Rectangle<float> cap (x - 2.0f, track.getY() - 2.0f, 4.0f, track.getHeight() + 4.0f);
    g.setColour (t.dark ? emissive (t.orange) : t.orange.darker (0.15f));
    g.fillRoundedRectangle (cap, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (t.dark ? 0.7f : 0.85f));
    g.fillRoundedRectangle (cap.reduced (1.2f, 3.0f), 0.8f);
    if (hover.value > 0.01f)
    {
        g.setColour (t.orange.withAlpha (0.45f * hover.value));
        g.drawRoundedRectangle (track.expanded (1.2f), 8.0f, 1.2f);
    }
    drawText (g, juce::String (juce::roundToInt (value * 100.0f)) + " %",
              { static_cast<float> (getWidth()) - readoutWidth, 0.0f, readoutWidth, static_cast<float> (getHeight()) }, Fonts::mono (10.0f),
              t.dark ? emissive (t.orange) : t.orange.darker (0.38f), juce::Justification::centredRight);
}

void OmenAmount::mouseDown (const juce::MouseEvent&) { dragStart = value; }

void OmenAmount::mouseDrag (const juce::MouseEvent& e)
{
    const float span = groove().getWidth() * (e.mods.isShiftDown() ? 6.0f : 1.0f);
    setValue (dragStart + static_cast<float> (e.getDistanceFromDragStartX()) / juce::jmax (1.0f, span));
}

void OmenAmount::mouseUp (const juce::MouseEvent&) {}

void OmenAmount::mouseDoubleClick (const juce::MouseEvent&) { setValue (defaultValue); }

void OmenAmount::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    setValue (value + (w.deltaX != 0.0f ? w.deltaX : w.deltaY) * (e.mods.isShiftDown() ? 0.005f : 0.025f));
}

void OmenAmount::animate (float dt)
{
    if (! hover.moving())
        return;
    hover.step (dt, 0.16f);
    repaint();
}

//==============================================================================
// OmenNumber

OmenNumber::OmenNumber (AuguryModel& m) : model (m)
{
    setInterceptsMouseClicks (false, false);
    shown = model.getLastSeed();
}

void OmenNumber::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "omen number");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat();
    if (shown == 0)
    {
        drawText (g, "No omen cast yet", r, Fonts::jost (11.0f, false, 0.04f), t.caption, juce::Justification::centredRight);
        return;
    }
    const auto text = juce::String::fromUTF8 ("OMEN \xe2\x84\x96 ") + juce::String (shown);
    const auto ink = t.ink.interpolatedWith (t.dark ? emissive (t.orange) : t.orange, flash.value);
    drawText (g, text, r, Fonts::light (19.0f, 0.12f), ink, juce::Justification::centredRight);
}

void OmenNumber::animate (float dt)
{
    const auto seed = model.getLastSeed();
    if (seed != shown)
    {
        shown = seed;
        flash.snap (1.0f);
        flash.target = 0.0f;
        repaint();
        return;
    }
    if (! flash.moving())
        return;
    if (reducedMotion)
        flash.snap (0.0f);
    else
        flash.step (dt, 0.6f);
    repaint();
}

} // namespace augur5::spatial
