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
// MorphField

MorphField::MorphField (AuguryModel& m) : model (m)
{
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::CrosshairCursor);
    setTooltip ("Drag the bird: the corner sounds blend by their distance; switches follow the nearest corner");
}

juce::Rectangle<float> MorphField::field() const { return getLocalBounds().toFloat().reduced (58.0f, 58.0f); }

juce::Point<float> MorphField::corner (int c) const
{
    const auto f = field();
    return { c % 2 == 0 ? f.getX() : f.getRight(), c < 2 ? f.getY() : f.getBottom() };
}

juce::Point<float> MorphField::toField (juce::Point<float> n) const
{
    const auto f = field();
    return { f.getX() + n.x * f.getWidth(), f.getY() + n.y * f.getHeight() };
}

void MorphField::moveTo (juce::Point<float> p)
{
    const auto f = field();
    model.setPosition ({ juce::jlimit (0.0f, 1.0f, (p.x - f.getX()) / f.getWidth()), juce::jlimit (0.0f, 1.0f, (p.y - f.getY()) / f.getHeight()) });
}

void MorphField::mouseDown (const juce::MouseEvent& e)
{
    model.beginMorph();
    moveTo (e.position);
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

    // The screen and the templum: a fine grid, the two axes, two circles of the sky.
    body.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 12.0f);
        cg.setColour (t.screenGrid);
        for (int i = 1; i < 12; ++i)
        {
            const float x = f.getX() + f.getWidth() * static_cast<float> (i) / 12.0f;
            const float y = f.getY() + f.getHeight() * static_cast<float> (i) / 12.0f;
            cg.fillRect (x, f.getY(), 0.8f, f.getHeight());
            cg.fillRect (f.getX(), y, f.getWidth(), 0.8f);
        }
        cg.setColour (t.screenGrid.brighter (0.6f));
        cg.drawRect (f, 1.0f);
        cg.fillRect (f.getCentreX() - 0.5f, f.getY(), 1.0f, f.getHeight());
        cg.fillRect (f.getX(), f.getCentreY() - 0.5f, f.getWidth(), 1.0f);
        for (const float k : { 0.24f, 0.46f })
        {
            const float rr = juce::jmin (f.getWidth(), f.getHeight()) * k;
            cg.drawEllipse (f.getCentreX() - rr, f.getCentreY() - rr, rr * 2.0f, rr * 2.0f, 0.9f);
        }
    });

    juce::Graphics::ScopedSaveState clip (g);
    g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
    const auto w = model.weights();
    const bool active = model.filledCount() >= 2;
    for (int c = 0; c < AuguryModel::numCorners; ++c)
    {
        const auto at = corner (c);
        const bool filled = model.isFilled (c);
        const float weight = active && filled ? w[static_cast<size_t> (c)] : 0.0f;
        if (weight > 0.001f)
            drawGlow (g, at, f.getWidth() * (0.16f + 0.42f * weight), cornerColour (c), 0.18f + 0.55f * weight);
        drawBadge (g, juce::Rectangle<float> (32.0f, 32.0f).withCentre (at), c, filled, true);
        const bool left = c % 2 == 0, top = c < 2;
        const juce::Rectangle<float> label (left ? at.x + 24.0f : at.x - 24.0f - 250.0f, top ? at.y - 34.0f : at.y + 18.0f, 250.0f, 16.0f);
        const auto just = left ? juce::Justification::centredLeft : juce::Justification::centredRight;
        drawText (g, filled ? model.getName (c) : juce::String ("EMPTY"), label, Fonts::jost (12.0f, filled, 0.02f), filled ? t.screenText : t.screenCaption,
                  just);
        if (filled && active)
            drawText (g, juce::String (juce::roundToInt (weight * 100.0f)) + " %", label.translated (0.0f, top ? -17.0f : 17.0f), Fonts::mono (9.0f),
                      emissive (cornerColour (c)), just);
    }

    // The flight's trail, then the bird.
    for (size_t i = 1; i < trail.size(); ++i)
    {
        g.setColour (t.screenText.withAlpha (0.45f * static_cast<float> (i) / static_cast<float> (trail.size())));
        g.drawLine ({ toField (trail[i - 1]), toField (trail[i]) }, 1.2f);
    }
    const auto p = toField (model.getPosition());
    drawGlow (g, p, 34.0f, t.orange, 0.55f);
    g.setColour (emissive (t.orange).withAlpha (0.5f));
    g.drawEllipse (p.x - 15.0f, p.y - 15.0f, 30.0f, 30.0f, 1.0f);
    g.setColour (juce::Colours::white);
    g.strokePath (birdPath (12.0f, reducedMotion ? 0.3f : std::sin (flap)), juce::PathStrokeType (1.8f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                  juce::AffineTransform::translation (p.x, p.y));

    if (! active)
        drawText (g, "Capture a sound into two or more corners, then fly the bird between them.",
                  { f.getX(), f.getCentreY() + 86.0f, f.getWidth(), 16.0f }, Fonts::jost (10.5f, false, 0.04f), t.screenCaption,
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
    if (moved || p != shownBird)
    {
        shownBird = p;
        repaint();
    }
    else if (! reducedMotion)
    {
        // Only the wings beat: repaint the bird alone.
        flap += dt * 7.5f;
        const auto at = toField (p);
        repaint (juce::Rectangle<float> (72.0f, 72.0f).withCentre (at).getSmallestIntegerContainer());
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
