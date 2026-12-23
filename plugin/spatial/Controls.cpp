#include "Controls.h"

#include "AugurBinary.h"
#include "KnobArt.h"

#include <cmath>

namespace augur5::spatial
{

namespace
{
constexpr float deg (float d) { return d * juce::MathConstants<float>::pi / 180.0f; }

juce::Path iconPath (Key::Icon icon)
{
    switch (icon)
    {
        case Key::Icon::saw: return juce::Drawable::parseSVGPath ("M2 12 L12 2 L12 12 L22 2");
        case Key::Icon::pulse: return juce::Drawable::parseSVGPath ("M2 12 L2 2 L10 2 L10 12 L16 12 L16 2 L22 2");
        case Key::Icon::triangle: return juce::Drawable::parseSVGPath ("M2 12 L7 2 L12 12 L17 2 L22 12");
        case Key::Icon::square: return juce::Drawable::parseSVGPath ("M2 12 L2 2 L12 2 L12 12 L22 12 L22 2");
        case Key::Icon::sampleHold: return juce::Drawable::parseSVGPath ("M2 10 L6 10 L6 4 L11 4 L11 12 L16 12 L16 6 L22 6");
        case Key::Icon::sine: return juce::Drawable::parseSVGPath ("M2 7 C4.5 0.5 9.5 0.5 12 7 C14.5 13.5 19.5 13.5 22 7");
        case Key::Icon::sawDown: return juce::Drawable::parseSVGPath ("M2 2 L12 12 L12 2 L22 12");
        case Key::Icon::smooth: return juce::Drawable::parseSVGPath ("M2 9 C5 9 6 3 9 3 C12 3 12 12 15.5 12 C19 12 19 6 22 6");
        case Key::Icon::none: break;
    }
    return {};
}

// The popup menus of choices and of the header, in the theme's colours.
void showMenu (juce::PopupMenu& menu, juce::Component* target, std::function<void (int)> done)
{
    if (menuPickForTools)
    {
        done (menuPickForTools (menu));
        return;
    }
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (target), std::move (done));
}
} // namespace

//==============================================================================
// ParamLink

ParamLink::ParamLink (APVTS& state, const juce::String& id) : param (state.getParameter (id)) { jassert (param != nullptr); }

juce::String ParamLink::text() const { return param != nullptr ? param->getCurrentValueAsText() : juce::String(); }
juce::String ParamLink::name() const { return param != nullptr ? param->getName (64) : juce::String(); }

juce::StringArray ParamLink::choices() const
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
        return c->choices;
    juce::StringArray out;
    if (auto* i = dynamic_cast<juce::AudioParameterInt*> (param))
        for (int v = i->getRange().getStart(); v <= i->getRange().getEnd(); ++v)
            out.add (juce::String (v));
    else if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        out.addArray ({ "OFF", "ON" });
    return out;
}

int ParamLink::index() const noexcept
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
        return c->getIndex();
    if (auto* i = dynamic_cast<juce::AudioParameterInt*> (param))
        return i->get() - i->getRange().getStart();
    if (auto* b = dynamic_cast<juce::AudioParameterBool*> (param))
        return b->get() ? 1 : 0;
    return juce::roundToInt (value());
}

int ParamLink::numSteps() const noexcept
{
    if (auto* c = dynamic_cast<juce::AudioParameterChoice*> (param))
        return c->choices.size();
    if (auto* i = dynamic_cast<juce::AudioParameterInt*> (param))
        return i->getRange().getLength() + 1;
    if (dynamic_cast<juce::AudioParameterBool*> (param) != nullptr)
        return 2;
    return 0;
}

void ParamLink::begin()
{
    if (param != nullptr && ! inGesture)
    {
        param->beginChangeGesture();
        inGesture = true;
    }
}

void ParamLink::set (float normalised)
{
    if (param != nullptr)
        param->setValueNotifyingHost (juce::jlimit (0.0f, 1.0f, normalised));
}

void ParamLink::end()
{
    if (param != nullptr && inGesture)
    {
        param->endChangeGesture();
        inGesture = false;
    }
}

void ParamLink::setOnce (float normalised)
{
    begin();
    set (normalised);
    end();
}

void ParamLink::setIndex (int step)
{
    if (param == nullptr)
        return;
    step = juce::jlimit (0, juce::jmax (0, numSteps() - 1), step);
    float v = static_cast<float> (step);
    if (auto* i = dynamic_cast<juce::AudioParameterInt*> (param))
        v += static_cast<float> (i->getRange().getStart());
    setOnce (param->convertTo0to1 (v));
}

//==============================================================================
// The knobs' bodies (KnobArt.h): the pictures the ray tracer made, at each size the interface draws them, ready for
// the platform's renderer. Message thread.
KnobBodies::~KnobBodies() = default;

const std::vector<juce::Image>* KnobBodies::frames (knobart::Style style, ThemeId themeId, float pixels)
{
    const int s = static_cast<int> (style), th = static_cast<int> (themeId);
    const auto& geo = knobart::geometry[s];
    // The pictures' side at this size: a picture spans 2 halfExtent units, the knob 2 radius.
    const int side = juce::jmax (8, juce::roundToInt (pixels * knobart::halfExtent / geo.radius));
    const auto key = (s * numThemes + th) * 4096 + side;
    if (auto found = sized.find (key); found != sized.end())
        return &found->second;

    auto& row = rows[static_cast<size_t> (s * numThemes + th)];
    if (! row.isValid())
    {
        const juce::String name = juce::String ("knob_") + geo.name + "_" + knobart::themeNames[th] + "_png";
        int size = 0;
        if (const auto* data = AugurBinary::getNamedResource (name.toRawUTF8(), size); data != nullptr)
            row = juce::SoftwareImageType().convert (juce::ImageFileFormat::loadFrom (data, static_cast<size_t> (size))
                                                         .convertedToFormat (juce::Image::ARGB));
        if (! row.isValid())
            return nullptr;
    }
    std::vector<juce::Image> out;
    const int picture = geo.picture;
    for (int f = 0; f * picture < row.getWidth(); ++f)
        out.push_back (juce::NativeImageType().convert (areaScaled (row, { f * picture, 0, picture, picture }, side, side)));
    return &sized.emplace (key, std::move (out)).first->second;
}

knobart::Style styleFor (int diameter)
{
    // AUGUR's sizes: 34 and 36 small, 40 to 48 middle, 58 and 64 large.
    return diameter >= 56 ? knobart::Style::skirt : (diameter >= 40 ? knobart::Style::knurl : knobart::Style::turret);
}

//==============================================================================
// ValueEntry

ValueEntry::ValueEntry (const ParamLink& l, juce::Colour accent) : link (l)
{
    const auto& t = theme();
    setFont (Fonts::mono (9.5f));
    setJustification (juce::Justification::centred);
    setIndents (2, 1);
    setColour (backgroundColourId, t.screenTop);
    setColour (textColourId, t.screenText);
    setColour (outlineColourId, accent.withAlpha (0.7f));
    setColour (focusedOutlineColourId, accent);
    setColour (highlightColourId, accent.withAlpha (0.35f));
    setColour (highlightedTextColourId, t.screenText);
    setColour (juce::CaretComponent::caretColourId, emissive (accent));
    setSelectAllWhenFocused (true);
    // The value as the parameter writes it, its unit after it ("0.00 st", "1200.0 Hz").
    auto shown = link.text();
    if (auto* p = link.get(); p != nullptr && p->getLabel().isNotEmpty() && ! shown.containsIgnoreCase (p->getLabel()))
        shown << " " << p->getLabel();
    setText (shown, false);
    setTooltip ("Type a value, then Return (Escape leaves it)");
    onReturnKey = [this] { finish (true); };
    onEscapeKey = [this] { finish (false); };
    onFocusLost = [this] { finish (false); };
}

namespace
{
bool hasDigit (const juce::String& text) { return text.containsAnyOf ("0123456789"); }
double numberIn (const juce::String& text) { return text.retainCharacters ("+-0123456789.").getDoubleValue(); }

// How many of a text's smallest unit its unit holds: "kHz" or "k" 1000 (Hz), "s" 1000 (ms), anything else 1.
double unitScale (const juce::String& text)
{
    const auto t = text.trim().toLowerCase();
    if (t.endsWith ("khz") || t.endsWith ("k"))
        return 1000.0;
    if (t.endsWith ("s") && ! t.endsWith ("ms"))
        return 1000.0;
    return 1.0;
}

// A value text as one number in its smallest unit: "3.56 kHz" 3560, "1.20 s" 1200, "+50 %" 50.
double shownNumber (const juce::String& text) { return numberIn (text) * unitScale (text); }
} // namespace

bool ValueEntry::apply (ParamLink& link, const juce::String& text)
{
    auto* p = link.get();
    auto typed = text.trim();
    if (p == nullptr || typed.isEmpty())
        return false;

    // A choice or a switch takes one of its names, or the number one of them shows ("24" for "24 dB", "1" for "+1").
    const bool stepped = dynamic_cast<juce::AudioParameterChoice*> (p) != nullptr || dynamic_cast<juce::AudioParameterBool*> (p) != nullptr;
    if (stepped)
    {
        const auto names = link.choices();
        int pick = names.indexOf (typed, true);
        if (pick < 0 && hasDigit (typed))
            for (int i = 0; i < names.size() && pick < 0; ++i)
                if (hasDigit (names[i]) && std::abs (numberIn (names[i]) - numberIn (typed)) < 1.0e-6)
                    pick = i;
        if (pick < 0 && dynamic_cast<juce::AudioParameterBool*> (p) != nullptr)
            pick = typed.equalsIgnoreCase ("on") || typed == "1" ? 1 : (typed.equalsIgnoreCase ("off") || typed == "0" ? 0 : -1);
        if (pick < 0)
            return false;
        link.setIndex (pick);
        return true;
    }

    if (typed.containsIgnoreCase ("inf")) // "-inf dB": the bottom of a level
    {
        link.setOnce (typed.startsWithChar ('-') ? 0.0f : 1.0f);
        return true;
    }
    if (! hasDigit (typed))
        return false;

    // The parameter's own text is the scale. Its texts are read where the range has a value (a level's bottom shows
    // "-inf dB", a high-pass's "OFF"): how many shown units one unit of the value is (100 for a 0..1 amount shown in %,
    // 1000 for seconds shown in ms) and which unit a bare number is in (the one the bottom of the range shows: "800" is
    // 800 Hz, "20" over an attack is 20 ms, "4" over a reverb decay is 4 s).
    const auto textAt = [p] (float v) { return p->getText (v, 64); };
    double perUnit = 0.0;
    for (const float v : { 1.0f, 0.9f, 0.75f, 0.5f })
    {
        const double value = p->convertFrom0to1 (v);
        if (const auto t = textAt (v); hasDigit (t) && std::abs (value) > 1.0e-9 && std::abs (shownNumber (t)) > 1.0e-9)
        {
            perUnit = std::pow (10.0, std::round (std::log10 (std::abs (shownNumber (t) / value))));
            break;
        }
    }
    double bareScale = 1.0;
    for (const float v : { 0.0f, 0.1f, 0.25f, 0.5f })
        if (const auto t = textAt (v); hasDigit (t))
        {
            bareScale = unitScale (t);
            break;
        }
    if (perUnit <= 0.0)
    {
        link.setOnce (p->getValueForText (typed));
        return true;
    }
    const bool bare = typed.removeCharacters ("+-0123456789. ").isEmpty();
    const double shown = numberIn (typed) * (bare ? bareScale : unitScale (typed));
    link.setOnce (juce::jlimit (0.0f, 1.0f, p->convertTo0to1 (static_cast<float> (shown / perUnit))));
    return true;
}

void ValueEntry::finish (bool set)
{
    if (done)
        return;
    done = true;
    if (set)
        apply (link, getText());
    // Removed by its owner after this callback has returned.
    if (auto close = std::move (onClose))
        juce::MessageManager::callAsync (std::move (close));
}

//==============================================================================
// LedKnob

LedKnob::LedKnob (APVTS& state, const juce::String& paramId, const juce::String& n, int diameter, juce::Colour c, bool bi, float labelWidth)
    : link (state, paramId), name (n), d (diameter), role (Accent::of (c)), bipolar (bi),
      labelW (labelWidth > 0.0f ? labelWidth : static_cast<float> (diameter) + 40.0f)
{
    setComponentID (paramId);
    shown.snap (link.normalised());
    setTooltip (link.name());
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void LedKnob::place (int cx, int cy)
{
    const int halfW = juce::jmax (d / 2 + 18, juce::roundToInt (labelW * 0.5f) + 1);
    setBounds (cx - halfW, cy - d / 2 - 16, halfW * 2, d + 47);
}

juce::Point<float> LedKnob::centre() const { return { static_cast<float> (getWidth()) * 0.5f, static_cast<float> (d) * 0.5f + 16.0f }; }

juce::Rectangle<float> LedKnob::labelArea() const
{
    return { (static_cast<float> (getWidth()) - labelW) * 0.5f, static_cast<float> (d) + 29.0f, labelW, 18.0f };
}

bool LedKnob::hitTest (int x, int y)
{
    const auto p = juce::Point<float> (static_cast<float> (x), static_cast<float> (y));
    if (p.getDistanceFrom (centre()) <= static_cast<float> (d) * 0.5f + 10.0f)
        return true;
    return labelArea().contains (p);
}

void LedKnob::paint (juce::Graphics& g)
{
    if (dragging || hover.value > 0.01f || touch.value > 0.01f || shown.moving())
    {
        paintKnob (g);
        return;
    }
    if (shown.value != stillValue)
    {
        still.invalidate();
        stillValue = shown.value;
    }
    still.draw (g, {}, getWidth(), getHeight(), [this] (juce::Graphics& cg) { paintKnob (cg); });
}

void LedKnob::paintKnob (juce::Graphics& g)
{
    LayoutScope scope (this, "knob " + name);
    const auto accent = role.get();
    const auto& t = theme();
    const auto c = centre();
    const float r = static_cast<float> (d) * 0.5f;
    recordShape ({ c.x - r - 8.5f, c.y - r - 8.5f, (r + 8.5f) * 2.0f, (r + 8.5f) * 2.0f });

    // The knob: a modelled body (KnobArt.h) on the panel, its printed scale around it, the line on its top. No light.
    const auto style = styleFor (d);
    const auto& geo = knobart::geometry[static_cast<int> (style)];
    const float unit = r / geo.radius; // pixels per unit of the model
    const float tilt = deg (knobart::tiltDegrees), lean = std::cos (tilt), rise = std::sin (tilt);
    const float zc = geo.height * knobart::centreHeight;
    const auto project = [&] (float x, float y, float z) { return juce::Point<float> (c.x + x * unit, c.y - (y * lean + (z - zc) * rise) * unit); };

    // The scale printed on the panel: eleven ticks, the ends and the middle longer (a bipolar knob's middle longest).
    {
        juce::Path ticks;
        for (int k = 0; k <= 10; ++k)
        {
            const float a = deg (-135.0f + 27.0f * static_cast<float> (k));
            const float reach = bipolar && k == 5 ? 1.32f : (k % 5 == 0 ? 1.27f : 1.21f);
            const float r0 = 1.13f * geo.radius / 0.96f, r1 = reach * geo.radius / 0.96f;
            const auto p0 = project (r0 * std::sin (a), r0 * std::cos (a), 0.0f), p1 = project (r1 * std::sin (a), r1 * std::cos (a), 0.0f);
            ticks.addLineSegment ({ p0, p1 }, d >= 46 ? 1.3f : 1.1f);
        }
        g.setColour (t.label.withAlpha (t.dark ? 0.42f : 0.55f));
        g.fillPath (ticks);
    }

    const float v = shown.value;
    const float turn = deg (135.0f - 270.0f * v); // counter-clockwise, as the model turns
    const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (const auto* frames = bodies->frames (style, themeId(), static_cast<float> (d) * scale); frames != nullptr && ! frames->empty())
    {
        int frame = 0;
        if (geo.symmetry > 0)
        {
            const float repeat = 2.0f * juce::MathConstants<float>::pi / static_cast<float> (geo.symmetry);
            const float phase = std::fmod (std::fmod (turn, repeat) + repeat, repeat) / repeat;
            frame = juce::roundToInt (phase * static_cast<float> (frames->size())) % static_cast<int> (frames->size());
        }
        const auto& img = (*frames)[static_cast<size_t> (frame)];
        const float side = static_cast<float> (img.getWidth()) / scale;
        g.setOpacity (1.0f);
        g.drawImageTransformed (img, juce::AffineTransform::scale (1.0f / scale).translated (c.x - side * 0.5f, c.y - side * 0.5f));
    }

    // The line on the top, painted (or engraved and filled) in the section colour, turned with the value.
    {
        const float half = juce::jmax (geo.pointerHalfWidth, 0.75f / unit);
        const float cs = std::cos (turn), sn = std::sin (turn);
        const auto corner = [&] (float x, float y) { return project (x * cs - y * sn, x * sn + y * cs, geo.pointerZ); };
        juce::Path line;
        line.startNewSubPath (corner (-half, geo.pointerFrom));
        line.lineTo (corner (half, geo.pointerFrom));
        line.lineTo (corner (half, geo.pointerTo));
        line.lineTo (corner (-half, geo.pointerTo));
        line.closeSubPath();
        g.setColour (accent);
        g.fillPath (line);
    }

    // The name, or the exact value while the hand is on it.
    const auto area = labelArea();
    if ((hover.value > 0.5f || dragging) && ! recording)
        drawText (g, link.text(), area, Fonts::mono (9.5f), t.dark ? emissive (accent) : accent.darker (0.38f), juce::Justification::centredTop);
    else
        drawText (g, name, area, d <= 36 ? Fonts::jost (8.5f, true, 0.08f) : Fonts::jost (9.5f, true, 0.12f), t.label, juce::Justification::centredTop);
}

void LedKnob::mouseEnter (const juce::MouseEvent&) { hover.target = 1.0f; }

void LedKnob::mouseExit (const juce::MouseEvent&)
{
    if (! dragging)
        hover.target = 0.0f;
}

void LedKnob::openValueEntry()
{
    entry = std::make_unique<ValueEntry> (link, role.get());
    entry->onClose = [safe = juce::Component::SafePointer<LedKnob> (this)] {
        if (safe != nullptr)
            safe->entry.reset();
    };
    addAndMakeVisible (*entry);
    const float w = juce::jmax (labelW, 64.0f);
    const juce::Rectangle<float> field ((static_cast<float> (getWidth()) - w) * 0.5f, static_cast<float> (d) + 28.0f, w, 20.0f);
    entry->setBounds (field.getIntersection (getLocalBounds().toFloat()).toNearestInt());
    entry->grabKeyboardFocus();
}

void LedKnob::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        openValueEntry();
        return;
    }
    dragging = true;
    dragStart = link.normalised();
    touch.target = 1.0f;
    link.begin();
    repaint();
}

void LedKnob::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    const float sensitivity = e.mods.isShiftDown() ? 1800.0f : 240.0f;
    link.set (dragStart - static_cast<float> (e.getDistanceFromDragStartY()) / sensitivity);
    shown.snap (link.normalised());
    repaint();
}

void LedKnob::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;
    dragging = false;
    link.end();
    touch.target = 0.0f;
    if (! isMouseOver())
        hover.target = 0.0f;
    repaint();
}

void LedKnob::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        link.setOnce (link.defaultNormalised()); // the knob glides back
}

void LedKnob::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    link.setOnce (link.normalised() + w.deltaY * (e.mods.isShiftDown() ? 0.01f : 0.05f));
}

void LedKnob::animate (float dt)
{
    bool changed = hover.moving() || touch.moving();
    hover.step (dt, 0.16f);
    touch.step (dt, 0.22f);
    if (! dragging)
    {
        shown.target = link.normalised(); // the host's automation, a preset, undo
        if (reducedMotion)
            shown.snap (shown.target);
        if (shown.moving())
        {
            shown.step (dt, 0.32f);
            changed = true;
        }
    }
    if (dimmed)
    {
        const float want = dimmed() ? 1.0f : 0.0f;
        if (want != dim)
        {
            dim = want;
            setAlpha (1.0f - 0.62f * dim);
        }
    }
    if (changed)
        repaint();
}

//==============================================================================
// Keys

juce::Rectangle<float> drawKeyFace (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, float light, float press, float hoverAmount)
{
    const auto& t = theme();
    // The modelled key: up, or down while pressed or lit. Its picture spans whole pixels.
    const bool down = juce::jmax (press, light) > 0.5f;
    const auto area = r.expanded (knobart::keyMargin);
    const juce::Rectangle<int> whole (juce::roundToInt (area.getX()), juce::roundToInt (area.getY()), juce::roundToInt (area.getWidth()),
                                      juce::roundToInt (area.getHeight()));
    const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    juce::SharedResourcePointer<ModelArt> art;
    const auto picture = art->key (down, whole.getWidth(), whole.getHeight(), scale);
    const auto outline = whole.toFloat().reduced (knobart::keyMargin);
    if (picture.isValid())
    {
        g.setOpacity (1.0f);
        g.drawImageTransformed (picture, juce::AffineTransform::scale (1.0f / scale).translated (static_cast<float> (whole.getX()), static_cast<float> (whole.getY())));
    }
    else
    {
        g.setColour (t.keyTop);
        g.fillRoundedRectangle (outline, knobart::keyCorner);
    }
    const auto f = knobart::keyFace (outline.getX(), outline.getY(), outline.getWidth(), outline.getHeight(), down ? knobart::keyDown : knobart::keyUp);
    const juce::Rectangle<float> face (f.x, f.y, f.w, f.h);
    juce::Graphics::ScopedSaveState s (g);
    juce::Path top;
    top.addRoundedRectangle (face.reduced (0.6f), knobart::keyCorner - 0.6f);
    g.reduceClipRegion (top);
    // A dished top: it catches the light toward its back edge and falls into shade toward the front.
    juce::ColourGradient dish (juce::Colours::white.withAlpha (t.dark ? 0.06f : 0.25f), 0.0f, face.getY(), juce::Colours::black.withAlpha (t.dark ? 0.12f : 0.05f),
                               0.0f, face.getBottom(), false);
    dish.addColour (0.45, juce::Colours::white.withAlpha (0.0f));
    g.setGradientFill (dish);
    g.fillRect (face);
    if (light > 0.002f)
    {
        // Lit from inside: the colour fills the top and stays on it, a hot core under the surface and a bright inner rim,
        // like light behind frosted plastic.
        g.setGradientFill (juce::ColourGradient (accent.brighter (0.3f).withAlpha (light), 0.0f, face.getY(), accent.withAlpha (light), 0.0f, face.getBottom(), false));
        g.fillRect (face);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha ((t.neon ? 0.4f : 0.28f) * light), face.getCentreX(),
                                                 face.getY() + face.getHeight() * 0.35f, juce::Colours::white.withAlpha (0.0f), face.getX(),
                                                 face.getY() + face.getHeight() * 0.35f, true));
        g.fillRect (face);
        g.setColour (accent.brighter (0.8f).withAlpha (0.55f * light));
        g.drawRoundedRectangle (face.reduced (1.4f), knobart::keyCorner - 1.0f, 1.1f);
    }
    if (hoverAmount > 0.01f && light < 0.99f)
    {
        g.setColour ((t.dark ? juce::Colours::white : t.shadow).withAlpha (0.05f * hoverAmount * (1.0f - light)));
        g.fillRect (face);
    }
    return face;
}

Key::Key (const juce::String& txt, juce::Colour c, Icon i, bool led) : text (txt), role (Accent::of (c)), icon (i), showLed (led)
{
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Key::bind (APVTS& state, const juce::String& paramId, int step)
{
    link = ParamLink (state, paramId);
    setComponentID (paramId);
    onStep = step;
    setTooltip (link.name());
    on = link.index() == onStep;
    light.snap (on ? 1.0f : 0.0f);
}

void Key::setOn (bool shouldBeOn)
{
    if (on == shouldBeOn)
        return;
    on = shouldBeOn;
    light.target = on ? 1.0f : 0.0f;
    if (reducedMotion)
        light.snap (light.target);
    repaint();
}

void Key::paint (juce::Graphics& g)
{
    if (press.value > 0.001f || hover.value > 0.01f || light.moving() || press.moving() || hover.moving())
    {
        paintKey (g);
        return;
    }
    if (light.value != stillLight)
    {
        still.invalidate();
        stillLight = light.value;
    }
    still.draw (g, {}, getWidth(), getHeight(), [this] (juce::Graphics& cg) { paintKey (cg); });
}

void Key::paintKey (juce::Graphics& g)
{
    LayoutScope scope (this, "key " + text);
    const auto accent = role.get();
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (knobart::keyMargin);
    recordShape (r);
    const auto face = drawKeyFace (g, r, accent, light.value, press.value, hover.value);
    const auto ink = t.label.interpolatedWith (onText (accent), light.value);
    if (icon != Icon::none)
    {
        const auto path = iconPath (icon);
        g.setColour (ink);
        g.strokePath (path, juce::PathStrokeType (1.6f, juce::PathStrokeType::mitered, juce::PathStrokeType::butt),
                      juce::AffineTransform::translation (face.getCentreX() - 12.0f, face.getCentreY() - 7.0f));
        return;
    }
    const auto font = Fonts::jost (fontPx, true, 0.1f);
    const float tw = textWidth (font, text);
    const float padding = 8.0f, ledSpace = 13.0f; // (the modelled top is 2 px narrower than the key)
    auto place = showLed && toggles ? ledPlace : LedPlace::none;
    if (place == LedPlace::automatic)
        place = tw + ledSpace <= face.getWidth() - padding ? LedPlace::beside : LedPlace::top;
    const float besideSpace = place == LedPlace::beside ? ledSpace : 0.0f;
    const float available = face.getWidth() - padding - besideSpace;
    const float shownW = juce::jmin (tw, available);
    const float x0 = face.getCentreX() - (shownW + besideSpace) * 0.5f;
    if (place == LedPlace::beside || place == LedPlace::top)
    {
        const auto dot = place == LedPlace::beside ? juce::Rectangle<float> (x0, face.getCentreY() - 3.0f, 6.0f, 6.0f)
                                                   : juce::Rectangle<float> (face.getCentreX() - 7.0f, face.getY() + 3.0f, 14.0f, 2.5f);
        if (light.value > 0.01f)
        {
            juce::Graphics::ScopedSaveState s (g);
            juce::Path shape;
            shape.addRoundedRectangle (face, knobart::keyCorner);
            g.reduceClipRegion (shape); // the light's halo stays on the key
            drawGlow (g, dot.getCentre(), 8.0f, juce::Colours::white, 0.5f * light.value);
        }
        g.setColour (t.ledOff.interpolatedWith (juce::Colours::white, light.value));
        g.fillRoundedRectangle (dot, dot.getHeight() * 0.5f);
        if (light.value < 0.5f)
        {
            g.setColour (t.shadow.withAlpha (t.dark ? 0.6f : 0.18f));
            g.drawRoundedRectangle (dot.reduced (0.4f), dot.getHeight() * 0.5f - 0.4f, 0.8f);
        }
    }
    auto line = juce::Rectangle<float> (x0 + besideSpace, face.getY(), shownW + 1.0f, face.getHeight());
    if (place == LedPlace::top)
        line = line.withTrimmedTop (4.0f); // under the light's bar
    drawText (g, text, line, font, ink, juce::Justification::centredLeft);
}

void Key::mouseDown (const juce::MouseEvent&)
{
    press.snap (1.0f); // the key answers on press, not on release
    repaint();
}

void Key::mouseUp (const juce::MouseEvent& e)
{
    press.target = 0.0f;
    if (! getLocalBounds().contains (e.getPosition()))
        return;
    if (! toggles)
    {
        light.snap (1.0f); // a flash: the action was taken
        light.target = 0.0f;
        if (onClick)
            onClick();
        return;
    }
    const bool next = ! on;
    if (link.isValid() && ! follow)
        link.setIndex (next ? onStep : 0);
    setOn (next);
    if (onChange)
        onChange (next);
}

void Key::mouseEnter (const juce::MouseEvent&) { hover.target = 1.0f; }
void Key::mouseExit (const juce::MouseEvent&) { hover.target = 0.0f; }

void Key::animate (float dt)
{
    if (follow)
        setOn (follow());
    else if (link.isValid())
        setOn (link.index() == onStep);
    if (! (light.moving() || press.moving() || hover.moving()))
        return;
    light.step (dt, 0.14f);
    press.step (dt, 0.12f);
    hover.step (dt, 0.14f);
    repaint();
}

//==============================================================================
// KeyGroup

KeyGroup::KeyGroup (juce::StringArray i, juce::Colour c, int w, int g) : items (std::move (i)), role (Accent::of (c)), itemW (w), gap (g)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void KeyGroup::bind (APVTS& state, const juce::String& paramId)
{
    link = ParamLink (state, paramId);
    setComponentID (paramId);
    selected = juce::jlimit (0, items.size() - 1, link.index());
    slide.snap (static_cast<float> (selected));
}

juce::Rectangle<float> KeyGroup::itemBounds (int i) const
{
    return juce::Rectangle<float> (static_cast<float> (i * (itemW + gap)), 0.0f, static_cast<float> (itemW), static_cast<float> (getHeight())).reduced (2.5f, 3.0f);
}

void KeyGroup::setSelected (int index)
{
    index = juce::jlimit (0, items.size() - 1, index);
    if (index == selected)
        return;
    selected = index;
    slide.target = static_cast<float> (selected);
    if (reducedMotion)
        slide.snap (slide.target);
    repaint();
}

void KeyGroup::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "group " + items.joinIntoString ("/"));
    const auto accent = role.get();
    const auto& t = theme();
    const auto all = getLocalBounds().toFloat();
    recordShape (all);
    drawWell (g, all, 9.0f);
    // A row of keys: the chosen one down and lit (the light handed on as the choice slides).
    const float s = slide.value;
    for (int i = 0; i < items.size(); ++i)
    {
        const float nearness = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (s - static_cast<float> (i)));
        const auto face = drawKeyFace (g, itemBounds (i), accent, nearness, 0.0f, i == hot ? 1.0f : 0.0f);
        const auto colour = (i == hot ? t.ink : t.label).interpolatedWith (onText (accent), nearness);
        drawText (g, items[i], face, Fonts::jost (fontPx, true, 0.1f), colour, juce::Justification::centred);
    }
}

void KeyGroup::mouseDown (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, items.size() - 1, static_cast<int> (e.position.x / static_cast<float> (itemW + gap)));
    if (i == selected)
        return;
    if (link.isValid())
        link.setIndex (i);
    setSelected (i);
    if (onChange)
        onChange (i);
}

void KeyGroup::mouseMove (const juce::MouseEvent& e)
{
    const int i = juce::jlimit (0, items.size() - 1, static_cast<int> (e.position.x / static_cast<float> (itemW + gap)));
    if (i != hot)
    {
        hot = i;
        repaint();
    }
}

void KeyGroup::mouseExit (const juce::MouseEvent&)
{
    hot = -1;
    repaint();
}

void KeyGroup::animate (float dt)
{
    if (link.isValid())
        setSelected (link.index());
    if (! slide.moving())
        return;
    slide.step (dt, 0.26f, 1.0f);
    repaint();
}

//==============================================================================
// Choice

Choice::Choice (APVTS& state, const juce::String& paramId, juce::Colour c) : link (state, paramId), items (link.choices()), role (Accent::of (c))
{
    setComponentID (paramId);
    shownIndex = link.index();
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void Choice::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "choice " + items[shownIndex]);
    const auto accent = role.get();
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    drawScreen (g, r, 7.0f);
    float x = r.getX() + (prefix.isNotEmpty() ? 9.0f : 10.0f);
    if (prefix.isNotEmpty())
    {
        const auto small = Fonts::jost (7.0f, true, 0.1f);
        const float pw = textWidth (small, prefix);
        drawText (g, prefix, { x, r.getY(), pw + 1.0f, r.getHeight() }, small, t.screenCaption, juce::Justification::centredLeft);
        x += pw + 4.0f;
    }
    drawText (g, items[shownIndex], { x, r.getY(), r.getRight() - 18.0f - x, r.getHeight() }, Fonts::jost (10.0f, false, 0.04f), t.screenText,
              juce::Justification::centredLeft);
    juce::Path chevron;
    chevron.startNewSubPath (0.0f, 0.0f);
    chevron.lineTo (3.5f, 4.0f);
    chevron.lineTo (7.0f, 0.0f);
    const juce::Point<float> at (r.getRight() - 17.0f, r.getCentreY() - 2.0f);
    drawGlow (g, at + juce::Point<float> (3.5f, 2.0f), 8.0f, emissive (accent), isMouseOver() ? 0.6f : 0.3f);
    g.setColour (emissive (accent));
    g.strokePath (chevron, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded), juce::AffineTransform::translation (at));
    drawScreenGlass (g, r, 7.0f);
}

void Choice::mouseDown (const juce::MouseEvent&)
{
    juce::PopupMenu menu;
    for (int i = 0; i < items.size(); ++i)
        menu.addItem (i + 1, items[i], true, i == shownIndex);
    juce::Component::SafePointer<Choice> safe (this);
    showMenu (menu, this, [safe] (int result) {
        if (safe != nullptr && result > 0)
        {
            safe->link.setIndex (result - 1);
            safe->shownIndex = result - 1;
            safe->repaint();
        }
    });
}

void Choice::animate (float)
{
    const int i = juce::jlimit (0, juce::jmax (0, items.size() - 1), link.index());
    if (i != shownIndex)
    {
        shownIndex = i;
        repaint();
    }
    if (dimmed)
    {
        const float want = dimmed() ? 1.0f : 0.0f;
        if (want != dim)
        {
            dim = want;
            setAlpha (1.0f - 0.55f * dim);
        }
    }
}

//==============================================================================
// AmountBar

AmountBar::AmountBar (APVTS& state, const juce::String& paramId) : link (state, paramId)
{
    setComponentID (paramId);
    shown.snap (link.normalised());
    baseTip = link.name();
    setTooltip (baseTip);
    setRepaintsOnMouseActivity (false);
    setMouseCursor (juce::MouseCursor::LeftRightResizeCursor);
}

juce::Rectangle<float> AmountBar::groove() const
{
    const auto r = getLocalBounds().toFloat().withTrimmedRight (readoutWidth + 8.0f);
    return r.withSizeKeepingCentre (r.getWidth(), 14.0f);
}

void AmountBar::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "amount " + baseTip);
    const auto& t = theme();
    const auto track = groove();
    recordShape (track);
    drawWell (g, track, 7.0f);
    const float v = shown.value * 2.0f - 1.0f; // -1..1
    const auto inner = track.reduced (3.0f);
    const float cx = inner.getCentreX();
    const float x = cx + v * inner.getWidth() * 0.5f;
    const auto accent = ! isActive ? t.grey : (v >= 0.0f ? t.orange : t.cobalt);
    const float mag = std::abs (v);

    // The centre mark, then the light from it to the value (inside the groove only).
    g.setColour (t.caption.withAlpha (0.55f));
    g.fillRect (cx - 0.5f, track.getY() + 2.0f, 1.0f, track.getHeight() - 4.0f);
    if (mag > 0.002f)
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path shape;
        shape.addRoundedRectangle (track.reduced (1.0f), 6.0f);
        g.reduceClipRegion (shape);
        const juce::Rectangle<float> fill (juce::jmin (cx, x), inner.getY(), std::abs (x - cx), inner.getHeight());
        g.setGradientFill (juce::ColourGradient (accent.brighter (0.25f).withAlpha (isActive ? 0.95f : 0.45f), 0.0f, fill.getY(),
                                                 accent.withAlpha (isActive ? 0.95f : 0.45f), 0.0f, fill.getBottom(), false));
        g.fillRoundedRectangle (fill, 4.0f);
        if (isActive)
            drawGlow (g, { x, track.getCentreY() }, 12.0f, accent, (t.dark ? 0.7f : 0.45f) * (0.4f + 0.6f * mag));
    }
    // The cap: a small lit bar at the value.
    const juce::Rectangle<float> cap (x - 2.0f, track.getY() - 2.0f, 4.0f, track.getHeight() + 4.0f);
    g.setColour (t.dark ? emissive (accent) : accent.darker (0.15f));
    g.fillRoundedRectangle (cap, 2.0f);
    g.setColour (juce::Colours::white.withAlpha (t.dark ? 0.7f : 0.85f));
    g.fillRoundedRectangle (cap.reduced (1.2f, 3.0f), 0.8f);
    if (hover.value > 0.01f)
    {
        g.setColour (accent.withAlpha (0.45f * hover.value));
        g.drawRoundedRectangle (track.expanded (1.2f), 8.0f, 1.2f);
    }

    // The value.
    const int pct = juce::roundToInt (v * 100.0f);
    const auto text = (pct > 0 ? "+" : "") + juce::String (pct) + " %";
    const juce::Rectangle<float> readout (static_cast<float> (getWidth()) - readoutWidth, 0.0f, readoutWidth, static_cast<float> (getHeight()));
    const auto ink = pct == 0 || ! isActive ? t.caption : (t.dark ? emissive (accent) : accent.darker (0.38f));
    drawText (g, text, readout, Fonts::mono (10.0f), ink, juce::Justification::centredRight);
    if (! isActive && pct != 0)
    {
        // Struck through: this route does nothing (the tooltip says why).
        const float w = textWidth (Fonts::mono (10.0f), text);
        g.setColour (t.caption);
        g.fillRect (readout.getRight() - w - 1.0f, readout.getCentreY(), w + 2.0f, 1.0f);
    }
}

void AmountBar::mouseEnter (const juce::MouseEvent&) { hover.target = 1.0f; }

void AmountBar::mouseExit (const juce::MouseEvent&)
{
    if (! dragging)
        hover.target = 0.0f;
}

void AmountBar::openValueEntry()
{
    entry = std::make_unique<ValueEntry> (link, theme().orange);
    entry->onClose = [safe = juce::Component::SafePointer<AmountBar> (this)] {
        if (safe != nullptr)
            safe->entry.reset();
    };
    addAndMakeVisible (*entry);
    const float w = juce::jmin (static_cast<float> (getWidth()), juce::jmax (readoutWidth, 64.0f));
    entry->setBounds (juce::Rectangle<float> (static_cast<float> (getWidth()) - w, 0.0f, w, static_cast<float> (getHeight())).toNearestInt());
    entry->grabKeyboardFocus();
}

void AmountBar::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        openValueEntry();
        return;
    }
    dragging = true;
    dragStart = link.normalised();
    link.begin();
}

void AmountBar::mouseDrag (const juce::MouseEvent& e)
{
    if (! dragging)
        return;
    // The whole range across the groove (Shift: a sixth of it), from where the value was: no jump on the click.
    const float span = groove().getWidth() * (e.mods.isShiftDown() ? 6.0f : 1.0f);
    link.set (dragStart + static_cast<float> (e.getDistanceFromDragStartX()) / juce::jmax (1.0f, span));
    shown.snap (link.normalised());
    repaint();
}

void AmountBar::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;
    dragging = false;
    link.end();
    if (! isMouseOver())
        hover.target = 0.0f;
}

void AmountBar::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        link.setOnce (link.defaultNormalised());
}

void AmountBar::mouseWheelMove (const juce::MouseEvent& e, const juce::MouseWheelDetails& w)
{
    link.setOnce (link.normalised() + (w.deltaX != 0.0f ? w.deltaX : w.deltaY) * (e.mods.isShiftDown() ? 0.005f : 0.025f));
}

void AmountBar::animate (float dt)
{
    bool changed = hover.moving();
    hover.step (dt, 0.16f);
    if (! dragging)
    {
        shown.target = link.normalised();
        if (reducedMotion)
            shown.snap (shown.target);
        if (shown.moving())
        {
            shown.step (dt, 0.32f);
            changed = true;
        }
    }
    const bool nowActive = ! active || active();
    if (nowActive != isActive)
    {
        isActive = nowActive;
        setTooltip (isActive ? baseTip : baseTip + ": no effect. " + inactiveReason);
        changed = true;
    }
    if (changed)
        repaint();
}

//==============================================================================
// Fader3D

Fader3D::Fader3D (APVTS& state, const juce::String& paramId, const juce::String& l, juce::Colour c) : link (state, paramId), label (l), role (Accent::of (c))
{
    setComponentID (paramId);
    shownValue = link.normalised();
    setTooltip (link.name());
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

juce::Rectangle<float> Fader3D::track() const
{
    // The slot sits right of centre; the printed scale stands clear of the cap on its left.
    return { static_cast<float> (getWidth()) * 0.5f + 5.0f - 3.0f, 12.0f, 6.0f, static_cast<float> (getHeight()) - 22.0f - 24.0f };
}

void Fader3D::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "fader " + label);
    const auto accent = role.get();
    const auto& t = theme();
    const auto tr = track();
    recordShape ({ tr.getCentreX() - 25.0f, tr.getY() - 10.0f, 41.0f, tr.getHeight() + 20.0f });
    const float cx = tr.getCentreX();
    // The printed scale: eleven ticks left of the slot, the ends and the middle longer.
    g.setColour (t.label.withAlpha (t.dark ? 0.42f : 0.55f));
    for (int k = 0; k <= 10; ++k)
    {
        const float y = tr.getBottom() - tr.getHeight() * static_cast<float> (k) / 10.0f;
        const float len = k % 5 == 0 ? 6.0f : 3.5f;
        g.fillRect (cx - 16.0f - len, y - 0.5f, len, 1.0f);
    }
    // The slot, cut into the panel from end to end.
    const juce::Rectangle<float> slot (cx - 2.5f, tr.getY() - 6.0f, 5.0f, tr.getHeight() + 12.0f);
    g.setColour (t.dark ? juce::Colour (0xff040508) : t.well.darker (0.1f));
    g.fillRoundedRectangle (slot, 2.5f);
    g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.9f : 0.3f), 0.0f, slot.getY(), t.shadow.withAlpha (0.0f), 0.0f, slot.getY() + 8.0f, false));
    g.fillRoundedRectangle (slot, 2.5f);
    g.setColour (juce::Colours::white.withAlpha (t.dark ? 0.07f : 0.6f)); // its lower lip catches the light
    g.fillRect (slot.getX() + 1.0f, slot.getBottom() - 0.5f, slot.getWidth() - 2.0f, 1.0f);

    // The level: a line in the section colour from the bottom up to the cap (paint in the slot, no light).
    const float value = shownValue;
    const float y = tr.getBottom() - value * tr.getHeight();
    if (value > 0.001f)
    {
        const auto line = juce::Rectangle<float> (cx - 1.0f, y, 2.0f, tr.getBottom() + 4.0f - y);
        g.setGradientFill (juce::ColourGradient (t.dark ? emissive (accent) : accent, 0.0f, y, accent.withAlpha (0.45f), 0.0f, line.getBottom(), false));
        g.fillRoundedRectangle (line, 1.0f);
    }

    // The cap, modelled (KnobArt.h): its painted line on the value.
    const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const float half = 0.5f * knobart::faderPicture;
    juce::SharedResourcePointer<ModelArt> art;
    const auto cap = art->fader (scale);
    if (cap.isValid())
    {
        g.setOpacity (1.0f); // (an image takes the last colour's opacity)
        g.drawImageTransformed (cap, juce::AffineTransform::scale (1.0f / scale).translated (cx - half, y + knobart::faderLineRise() - half));
    }
    if (hover.value > 0.01f)
    {
        g.setColour ((t.dark ? juce::Colours::white : t.shadow).withAlpha (0.05f * hover.value));
        g.fillRoundedRectangle (juce::Rectangle<float> (knobart::faderWidth - 2.0f, knobart::faderDepth * 0.8f).withCentre ({ cx, y }), 2.0f);
    }
    const auto nameArea = labelArea();
    if ((hover.value > 0.5f || dragging) && ! recording)
        drawText (g, link.text(), nameArea, Fonts::mono (9.0f), t.dark ? emissive (accent) : accent.darker (0.38f), juce::Justification::centred);
    else
        drawText (g, label, nameArea, Fonts::jost (9.5f, true, 0.12f), t.label, juce::Justification::centred);
}

void Fader3D::setFromY (float y)
{
    const auto tr = track();
    link.set ((tr.getBottom() - y) / tr.getHeight());
    shownValue = link.normalised();
    repaint();
}

juce::Rectangle<float> Fader3D::labelArea() const { return { 0.0f, static_cast<float> (getHeight()) - 16.0f, static_cast<float> (getWidth()), 14.0f }; }

void Fader3D::openValueEntry()
{
    entry = std::make_unique<ValueEntry> (link, role.get());
    entry->onClose = [safe = juce::Component::SafePointer<Fader3D> (this)] {
        if (safe != nullptr)
            safe->entry.reset();
    };
    // Wider than the fader ("-12.0 dB" is 8 characters), so it sits in the section around it, over the fader's name and
    // clear of the knobs' names beside it.
    auto* host = getParentComponent() != nullptr ? getParentComponent() : static_cast<juce::Component*> (this);
    host->addAndMakeVisible (*entry);
    const auto field = labelArea().withSizeKeepingCentre (juce::jmax (static_cast<float> (getWidth()), 68.0f), 18.0f);
    entry->setBounds (host->getLocalArea (this, field).getIntersection (host->getLocalBounds().toFloat()).toNearestInt());
    entry->grabKeyboardFocus();
}

void Fader3D::mouseDown (const juce::MouseEvent& e)
{
    if (e.mods.isPopupMenu())
    {
        openValueEntry();
        return;
    }
    dragging = true;
    link.begin();
    setFromY (e.position.y);
}

void Fader3D::mouseDrag (const juce::MouseEvent& e)
{
    if (dragging)
        setFromY (e.position.y);
}

void Fader3D::mouseUp (const juce::MouseEvent&)
{
    if (! dragging)
        return;
    dragging = false;
    link.end();
    repaint();
}

void Fader3D::mouseDoubleClick (const juce::MouseEvent& e)
{
    if (! e.mods.isPopupMenu())
        link.setOnce (link.defaultNormalised());
}
void Fader3D::mouseEnter (const juce::MouseEvent&) { hover.target = 1.0f; }
void Fader3D::mouseExit (const juce::MouseEvent&) { hover.target = 0.0f; }

void Fader3D::animate (float dt)
{
    bool changed = false;
    if (! dragging && std::abs (link.normalised() - shownValue) > 1.0e-4f)
    {
        shownValue = link.normalised();
        changed = true;
    }
    if (hover.moving())
    {
        hover.step (dt, 0.16f);
        changed = true;
    }
    if (changed)
        repaint();
}

//==============================================================================
// Wheel3D

Wheel3D::Wheel3D (bool p, juce::Colour c, std::function<float()> r, std::function<void (float)> s)
    : pitch (p), role (Accent::of (c)), received (std::move (r)), send (std::move (s))
{
    setMouseCursor (juce::MouseCursor::UpDownResizeCursor);
}

void Wheel3D::paint (juce::Graphics& g)
{
    LayoutScope scope (this, pitch ? "wheel PITCH" : "wheel MOD");
    const auto accent = role.get();
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (0.5f);
    recordShape (r);
    g.setColour (t.dark ? juce::Colour (0xff06070a) : t.well.darker (0.08f));
    g.fillRoundedRectangle (r, 6.0f);
    g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.8f : 0.22f), 0.0f, r.getY(), t.shadow.withAlpha (0.0f), 0.0f, r.getY() + 14.0f, false));
    g.fillRoundedRectangle (r, 6.0f);

    // The cylinder: light in the middle, falling off towards the top and bottom.
    const auto body = r.reduced (3.5f, 5.0f);
    juce::ColourGradient cyl (t.domeLo, 0.0f, body.getY(), t.domeLo, 0.0f, body.getBottom(), false);
    cyl.addColour (0.5, t.domeHi);
    cyl.addColour (0.25, t.domeMid);
    cyl.addColour (0.75, t.domeMid);
    g.setGradientFill (cyl);
    g.fillRoundedRectangle (body, 3.0f);
    const float cy = body.getCentreY(), R = body.getHeight() * 0.5f;
    const float rot = pitch ? shown.value * 1.0f : (shown.value - 0.5f) * 2.0f;
    constexpr float step = 0.2f;
    for (float th = std::fmod (rot, step) - juce::MathConstants<float>::halfPi; th < juce::MathConstants<float>::halfPi; th += step)
    {
        const float y = cy + R * std::sin (th);
        const float k = std::cos (th);
        g.setColour (t.shadow.withAlpha ((t.dark ? 0.6f : 0.22f) * k));
        g.fillRect (body.getX() + 1.5f, y - 0.5f * k, body.getWidth() - 3.0f, juce::jmax (0.4f, 1.0f * k));
    }
    // The marker band.
    if (std::abs (rot) < 1.4f)
    {
        const float y = cy - R * std::sin (rot);
        const float k = std::cos (rot);
        drawGlow (g, { body.getCentreX(), y }, 10.0f, accent, (t.dark ? 0.8f : 0.45f) * k);
        g.setColour (accent.withAlpha (0.4f + 0.6f * k));
        g.fillRoundedRectangle (body.getX() + 1.0f, y - 2.0f * k, body.getWidth() - 2.0f, juce::jmax (1.0f, 4.0f * k), 1.5f);
    }
    // Edges of the slot over the wheel.
    g.setColour (t.shadow.withAlpha (t.dark ? 0.6f : 0.15f));
    g.drawRoundedRectangle (r, 6.0f, 1.0f);
}

void Wheel3D::mouseDown (const juce::MouseEvent&)
{
    held = true;
    grabValue = shown.value;
}

void Wheel3D::mouseDrag (const juce::MouseEvent& e)
{
    const float v = grabValue - static_cast<float> (e.getDistanceFromDragStartY()) / 90.0f;
    shown.snap (pitch ? juce::jlimit (-1.0f, 1.0f, v) : juce::jlimit (0.0f, 1.0f, v));
    if (send)
        send (shown.value);
    repaint();
}

void Wheel3D::mouseUp (const juce::MouseEvent&)
{
    held = false;
    if (pitch && send)
        send (0.0f); // the pitch wheel's spring
}

void Wheel3D::animate (float dt)
{
    if (held)
        return;
    shown.target = received ? received() : 0.0f;
    if (! shown.moving())
        return;
    if (reducedMotion)
        shown.snap (shown.target);
    else
        shown.step (dt, 0.08f);
    repaint();
}

//==============================================================================
// Led

Led::Led (const juce::String& c, juce::Colour a, std::function<float()> l) : caption (c), role (Accent::of (a)), level (std::move (l)) {}

void Led::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "led " + caption);
    const auto accent = role.get();
    const auto& t = theme();
    drawText (g, caption, { 0.0f, 0.0f, static_cast<float> (getWidth()), 12.0f }, Fonts::jost (8.5f, true, 0.24f), t.caption, juce::Justification::centred);
    const juce::Point<float> c (static_cast<float> (getWidth()) * 0.5f, 20.0f);
    recordShape ({ c.x - 4.0f, c.y - 4.0f, 8.0f, 8.0f });
    drawGlow (g, c, 11.0f, accent, (t.dark ? 0.9f : 0.6f) * shownLevel);
    g.setColour (t.ledOff.interpolatedWith (accent, shownLevel));
    g.fillEllipse (c.x - 3.2f, c.y - 3.2f, 6.4f, 6.4f);
    if (shownLevel > 0.3f)
    {
        g.setColour (juce::Colours::white.withAlpha (0.6f * shownLevel));
        g.fillEllipse (c.x - 1.2f, c.y - 1.4f, 2.4f, 2.4f);
    }
}

void Led::animate (float)
{
    const float l = juce::jlimit (0.0f, 1.0f, level ? level() : 0.0f);
    if (std::abs (l - shownLevel) < 0.01f)
        return;
    shownLevel = l;
    repaint();
}

//==============================================================================
// VoiceCounter

VoiceCounter::VoiceCounter (APVTS& state, const juce::String& paramId) : link (state, paramId)
{
    setComponentID (paramId);
    setTooltip (link.name());
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void VoiceCounter::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "voices");
    const auto& t = theme();
    drawText (g, "VOICES", { 0.0f, 0.0f, static_cast<float> (getWidth()), 14.0f }, Fonts::jost (9.5f, true, 0.12f), t.label, juce::Justification::centred);
    const juce::Rectangle<float> r (1.5f, 19.0f, static_cast<float> (getWidth()) - 3.0f, static_cast<float> (getHeight()) - 21.0f);
    recordShape (r);
    drawScreen (g, r, 7.0f);
    const auto orange = emissive (t.orange);
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path screen;
        screen.addRoundedRectangle (r, 7.0f);
        g.reduceClipRegion (screen);
        drawGlow (g, r.getCentre(), 18.0f, orange, 0.35f);
    }
    drawText (g, juce::String (juce::roundToInt (link.value())), r, Fonts::mono (15.0f), t.screenText, juce::Justification::centred);
    drawText (g, juce::String::fromUTF8 ("\xe2\x80\x93"), r.withWidth (22.0f), Fonts::jost (13.0f), t.screenCaption, juce::Justification::centred);
    drawText (g, "+", r.withTrimmedLeft (r.getWidth() - 22.0f), Fonts::jost (13.0f), t.screenCaption, juce::Justification::centred);
    drawScreenGlass (g, r, 7.0f);
}

void VoiceCounter::mouseDown (const juce::MouseEvent& e)
{
    if (e.position.x < static_cast<float> (getWidth()) / 3.0f)
        link.setIndex (link.index() - 1);
    else if (e.position.x > static_cast<float> (getWidth()) * 2.0f / 3.0f)
        link.setIndex (link.index() + 1);
    repaint();
}

void VoiceCounter::animate (float)
{
    const int v = link.index();
    if (v != shown)
    {
        shown = v;
        repaint();
    }
}

//==============================================================================
// TabBar

TabBar::TabBar (juce::StringArray n) : names (std::move (n)) { setMouseCursor (juce::MouseCursor::PointingHandCursor); }

namespace
{
juce::Font tabFont() { return Fonts::jost (9.5f, true, 0.16f); }
} // namespace

// Each tab is as wide as its name plus an equal share of the spare room, so a long name never squeezes.
juce::Rectangle<float> TabBar::tabBounds (int i) const
{
    const auto font = tabFont();
    const float gap = 3.0f;
    float total = 0.0f;
    for (const auto& n : names)
        total += textWidth (font, n);
    const float count = static_cast<float> (names.size());
    const float extra = (static_cast<float> (getWidth()) - 12.0f - gap * (count - 1.0f) - total) / count;
    float x = 6.0f;
    for (int k = 0; k < i; ++k)
        x += textWidth (font, names[k]) + extra + gap;
    return { x, 4.0f, textWidth (font, names[i]) + extra, static_cast<float> (getHeight()) - 8.0f };
}

void TabBar::setSelected (int index)
{
    index = juce::jlimit (0, names.size() - 1, index);
    if (index == selected)
        return;
    selected = index;
    slide.target = static_cast<float> (index);
    if (reducedMotion)
        slide.snap (slide.target);
    repaint();
}

void TabBar::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "tabs");
    const auto& t = theme();
    const auto all = getLocalBounds().toFloat();
    recordShape (all);
    drawWell (g, all, 12.0f);
    // A row of keys: the open page's down and lit (the light handed on as the choice slides).
    const float s = slide.value;
    for (int i = 0; i < names.size(); ++i)
    {
        const float nearness = juce::jlimit (0.0f, 1.0f, 1.0f - std::abs (s - static_cast<float> (i)));
        const auto face = drawKeyFace (g, tabBounds (i), t.orange, nearness, 0.0f, i == hot ? 1.0f : 0.0f);
        const auto base = i == hot ? t.ink : t.caption;
        drawText (g, names[i], face, tabFont(), base.interpolatedWith (onText (t.orange), nearness), juce::Justification::centred);
    }
}

void TabBar::mouseDown (const juce::MouseEvent& e)
{
    for (int i = 0; i < names.size(); ++i)
        if (tabBounds (i).contains (e.position) && i != selected)
        {
            setSelected (i);
            if (onChange)
                onChange (i);
        }
}

void TabBar::mouseMove (const juce::MouseEvent& e)
{
    int h = -1;
    for (int i = 0; i < names.size(); ++i)
        if (tabBounds (i).contains (e.position))
            h = i;
    if (h != hot)
    {
        hot = h;
        repaint();
    }
}

void TabBar::mouseExit (const juce::MouseEvent&)
{
    hot = -1;
    repaint();
}

void TabBar::animate (float dt)
{
    if (! slide.moving())
        return;
    slide.step (dt, 0.3f, 1.0f);
    repaint();
}

//==============================================================================
// IconButton

IconButton::IconButton (std::vector<juce::Path> p, const juce::String& tooltip) : paths (std::move (p)), tip (tooltip)
{
    setTooltip (tooltip);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

void IconButton::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "icon " + tip);
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat();
    recordShape (r.reduced (4.0f));
    if (hover.value > 0.01f)
    {
        g.setColour ((t.dark ? juce::Colours::white : t.shadow).withAlpha (0.07f * hover.value));
        g.fillEllipse (r.withSizeKeepingCentre (26.0f, 26.0f));
    }
    g.setColour (t.label.interpolatedWith (t.ink, hover.value));
    for (const auto& p : paths)
        g.strokePath (p, juce::PathStrokeType (1.4f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded),
                      juce::AffineTransform::translation (r.getCentreX() - 9.0f, r.getCentreY() - 9.0f));
}

void IconButton::mouseDown (const juce::MouseEvent&)
{
    if (onClick)
        onClick();
}

void IconButton::mouseEnter (const juce::MouseEvent&) { hover.target = 1.0f; }
void IconButton::mouseExit (const juce::MouseEvent&) { hover.target = 0.0f; }

void IconButton::animate (float dt)
{
    if (! hover.moving())
        return;
    hover.step (dt, 0.16f);
    repaint();
}

} // namespace augur5::spatial
