#include "Look.h"

#include "AugurBinary.h"
#include "KnobArt.h"

#include <cmath>
#include <map>

namespace augur5::spatial
{

namespace
{
using C = juce::Colour;

Theme makeWhite()
{
    Theme t;
    t.id = ThemeId::white;
    t.deskTop = C (0xffeef0f3);
    t.deskBottom = C (0xffd9dee5);
    t.deskGlow = C (0xffffffff);
    t.deskGlow2 = C (0x00ffffff);
    t.slabTop = C (0xffffffff);
    t.slabBottom = C (0xfff2f4f7);
    t.slabRim = C (0xffffffff);
    t.slabEdge = C (0x170e1420);
    t.well = C (0xffedf0f4);
    t.wellEdge = C (0xffffffff);
    t.ink = C (0xff14161b);
    t.label = C (0xff2c3036);
    t.caption = C (0xff5e636b);
    t.screenTop = C (0xff151a23);
    t.screenBottom = C (0xff07090d);
    t.screenBezel = C (0xffd5dae1);
    t.screenGrid = C (0x16ffffff);
    t.screenText = C (0xffeef1f6);
    t.screenCaption = C (0xff8f98a8);
    t.domeHi = C (0xffffffff);
    t.domeMid = C (0xffeef1f5);
    t.domeLo = C (0xffb9c0cb);
    t.domeRim = C (0xffffffff);
    t.keyTop = C (0xffffffff);
    t.keyBottom = C (0xffeaedf2);
    t.keyEdge = C (0x240e1420);
    t.ledOff = C (0xffcdd2da);
    t.shadow = C (0xff0e1420);
    t.shadowStrength = 1.0f;
    t.orange = C (0xfff07c22);
    t.cobalt = C (0xff3a6fd8);
    t.teal = C (0xff14a38b);
    t.violet = C (0xff7b61d9);
    t.amber = C (0xffe0a019);
    t.grey = C (0xff8a929e);
    return t;
}

Theme makeDark()
{
    Theme t;
    t.id = ThemeId::dark;
    t.dark = true;
    t.deskTop = C (0xff171a22);
    t.deskBottom = C (0xff08090c);
    t.deskGlow = C (0xff2b3342);
    t.deskGlow2 = C (0x002b3342);
    t.slabTop = C (0xff20242d);
    t.slabBottom = C (0xff15181e);
    t.slabRim = C (0x2effffff);
    t.slabEdge = C (0xcc000000);
    t.well = C (0xff101318);
    t.wellEdge = C (0x16ffffff);
    t.ink = C (0xfff1f3f7);
    t.label = C (0xffc8ced8);
    t.caption = C (0xff8c95a4);
    t.screenTop = C (0xff0a0d12);
    t.screenBottom = C (0xff030405);
    t.screenBezel = C (0xff2a2f38);
    t.screenGrid = C (0x14ffffff);
    t.screenText = C (0xffeef1f6);
    t.screenCaption = C (0xff7f8999);
    t.domeHi = C (0xff4d5462);
    t.domeMid = C (0xff2a2f38);
    t.domeLo = C (0xff0e1014);
    t.domeRim = C (0xff6c7584);
    t.keyTop = C (0xff2d323c);
    t.keyBottom = C (0xff1f232a);
    t.keyEdge = C (0xb3000000);
    t.ledOff = C (0xff2e333d);
    t.shadow = C (0xff000000);
    t.shadowStrength = 3.0f;
    t.orange = C (0xffff8a3d);
    t.cobalt = C (0xff5b9bff);
    t.teal = C (0xff2fd3b0);
    t.violet = C (0xffa08bff);
    t.amber = C (0xffffc24a);
    t.grey = C (0xff9aa3b2);
    return t;
}

// NEON: black glass under a violet night; the section colours become tubes of light (magenta, cyan, mint, violet,
// sodium yellow), every edge of a section is lit and every light blooms.
Theme makeNeon()
{
    Theme t;
    t.id = ThemeId::neon;
    t.dark = true;
    t.neon = true;
    t.bloom = 1.55f;
    t.deskTop = C (0xff0d0b20);
    t.deskBottom = C (0xff030309);
    t.deskGlow = C (0xff3a1466);
    t.deskGlow2 = C (0xff0a4660);
    t.slabTop = C (0xff15132c);
    t.slabBottom = C (0xff0b0a19);
    t.slabRim = C (0x38ffffff);
    t.slabEdge = C (0xff000000);
    t.well = C (0xff08071a);
    t.wellEdge = C (0x1cb8a8ff);
    t.ink = C (0xfff7f4ff);
    t.label = C (0xffdcd6f7);
    t.caption = C (0xffa49ccc);
    t.screenTop = C (0xff07061a);
    t.screenBottom = C (0xff020107);
    t.screenBezel = C (0xff221f3f);
    t.screenGrid = C (0x1c7ad9ff);
    t.screenText = C (0xfff4f1ff);
    t.screenCaption = C (0xff958fc2);
    t.domeHi = C (0xff433d68);
    t.domeMid = C (0xff252142);
    t.domeLo = C (0xff0b0918);
    t.domeRim = C (0xff7a70b8);
    t.keyTop = C (0xff292546);
    t.keyBottom = C (0xff1a1731);
    t.keyEdge = C (0xcc000000);
    t.ledOff = C (0xff2c2848);
    t.shadow = C (0xff000000);
    t.shadowStrength = 3.0f;
    t.orange = C (0xffff42d4); // magenta
    t.cobalt = C (0xff2bd6ff); // cyan
    t.teal = C (0xff35ffb4);   // mint
    t.violet = C (0xffa874ff);
    t.amber = C (0xffffd43c);
    t.grey = C (0xffa9a3cf);
    return t;
}

Theme& current()
{
    static Theme t = makeWhite();
    return t;
}

float luminance (juce::Colour c)
{
    const auto lin = [] (juce::uint8 v) {
        const float x = static_cast<float> (v) / 255.0f;
        return x <= 0.04045f ? x / 12.92f : std::pow ((x + 0.055f) / 1.055f, 2.4f);
    };
    return 0.2126f * lin (c.getRed()) + 0.7152f * lin (c.getGreen()) + 0.0722f * lin (c.getBlue());
}

// Legibility as in AUGUR-5: small captions are set larger, their tracking tightened.
float readableSize (float px) noexcept
{
    if (px <= 11.0f)
        return px * 1.3f;
    if (px <= 14.0f)
        return px * 1.16f;
    return px * 1.05f;
}

struct Typefaces
{
    juce::Typeface::Ptr regular, medium, light, michroma, mono;
    Typefaces()
    {
        using namespace AugurBinary;
        regular = juce::Typeface::createSystemTypefaceFor (JostRegular_ttf, JostRegular_ttfSize);
        medium = juce::Typeface::createSystemTypefaceFor (JostMedium_ttf, JostMedium_ttfSize);
        light = juce::Typeface::createSystemTypefaceFor (JostLight_ttf, JostLight_ttfSize);
        michroma = juce::Typeface::createSystemTypefaceFor (MichromaRegular_ttf, MichromaRegular_ttfSize);
        mono = juce::Typeface::createSystemTypefaceFor (JetBrainsMonoMedium_ttf, JetBrainsMonoMedium_ttfSize);
    }
    static const Typefaces& get()
    {
        static const Typefaces t;
        return t;
    }
};

juce::Font make (const juce::Typeface::Ptr& tf, float px, float trackingEm)
{
    const float size = readableSize (px);
    const float tracking = px <= 11.0f ? trackingEm * 0.55f : trackingEm * 0.8f;
    return juce::Font (juce::FontOptions (tf).withPointHeight (size).withKerningFactor (tracking));
}

juce::Point<float> scopeOffset;
juce::String scopeOwner { "canvas" };

juce::Image glowSprite (juce::Colour c)
{
    juce::SharedResourcePointer<SharedImages> shared; // held by every open canvas: released with the last one
    auto& sprites = shared->glows;
    const auto key = c.withAlpha (1.0f).getARGB();
    auto it = sprites.find (key);
    if (it != sprites.end())
        return it->second;
    constexpr int n = 64;
    juce::Image img (juce::Image::ARGB, n, n, true);
    {
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < n; ++y)
            for (int x = 0; x < n; ++x)
            {
                const float dx = (static_cast<float> (x) + 0.5f) / (n * 0.5f) - 1.0f;
                const float dy = (static_cast<float> (y) + 0.5f) / (n * 0.5f) - 1.0f;
                const float d = std::sqrt (dx * dx + dy * dy);
                const float a = d >= 1.0f ? 0.0f : std::exp (-4.0f * d * d) * (1.0f - d);
                bd.setPixelColour (x, y, c.withAlpha (a));
            }
    }
    return sprites.emplace (key, img).first->second;
}

std::unique_ptr<juce::Drawable> loadSvg (const char* data, int size)
{
    return juce::Drawable::createFromImageData (data, static_cast<size_t> (size));
}

juce::File settingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
        .getChildFile ("TONAL LAB")
        .getChildFile ("AUGUR-5")
        .getChildFile ("spatial.xml");
}
} // namespace

//==============================================================================

const char* themeName (ThemeId id) noexcept
{
    switch (id)
    {
        case ThemeId::white: return "WHITE";
        case ThemeId::dark: return "DARK";
        case ThemeId::neon: return "NEON";
    }
    return "WHITE";
}

const Theme& theme() { return current(); }

void setTheme (ThemeId id)
{
    switch (id)
    {
        case ThemeId::white: current() = makeWhite(); break;
        case ThemeId::dark: current() = makeDark(); break;
        case ThemeId::neon: current() = makeNeon(); break;
    }
}

ThemeId themeId() { return current().id; }
bool isDark() { return current().dark; }

ThemeId loadSavedTheme()
{
    if (auto xml = juce::XmlDocument::parse (settingsFile()))
    {
        const auto name = xml->getStringAttribute ("theme");
        for (int i = 0; i < numThemes; ++i)
            if (name == themeName (static_cast<ThemeId> (i)))
                return static_cast<ThemeId> (i);
    }
    // No theme chosen yet: the skin chosen in AUGUR-5 1.7 and earlier (its settings file, never written by this one).
    if (auto old = juce::XmlDocument::parse (settingsFile().getSiblingFile ("settings.xml")))
    {
        const auto skin = old->getStringAttribute ("skin");
        if (skin == "NEON")
            return ThemeId::neon;
        if (skin == "IMPERIAL")
            return ThemeId::dark;
    }
    return ThemeId::white;
}

bool loadSavedReducedMotion()
{
    if (auto xml = juce::XmlDocument::parse (settingsFile()))
        return xml->getBoolAttribute ("reducedMotion", false);
    return false;
}

void saveSettings (ThemeId id, bool reduced)
{
    juce::XmlElement xml ("AUGUR5_SPATIAL_SETTINGS");
    xml.setAttribute ("theme", themeName (id));
    xml.setAttribute ("reducedMotion", reduced);
    const auto file = settingsFile();
    file.getParentDirectory().createDirectory();
    xml.writeTo (file);
}

namespace
{
std::array<juce::Colour, 6> accentsOf (const Theme& t) { return { t.orange, t.cobalt, t.teal, t.violet, t.amber, t.grey }; }
} // namespace

Accent Accent::of (juce::Colour c)
{
    const auto roles = accentsOf (theme());
    for (size_t i = 0; i < roles.size(); ++i)
        if (roles[i] == c)
            return { static_cast<int> (i), c };
    return { -1, c };
}

juce::Colour Accent::get() const
{
    if (role < 0 || role >= 6)
        return fixed;
    return accentsOf (theme())[static_cast<size_t> (role)];
}

juce::Colour emissive (juce::Colour c) { return c.brighter (0.25f); }

juce::Colour onText (juce::Colour fill)
{
    return 1.05f / (luminance (fill) + 0.05f) >= 4.5f ? juce::Colours::white : C (0xff14161b);
}

juce::Font Fonts::jost (float px, bool medium, float trackingEm)
{
    return make (medium ? Typefaces::get().medium : Typefaces::get().regular, px, trackingEm);
}
juce::Font Fonts::light (float px, float trackingEm) { return make (Typefaces::get().light, px, trackingEm); }
juce::Font Fonts::michroma (float px, float trackingEm) { return make (Typefaces::get().michroma, px, trackingEm); }
juce::Font Fonts::mono (float px) { return make (Typefaces::get().mono, px, 0.0f); }

float textWidth (const juce::Font& font, const juce::String& text) { return juce::GlyphArrangement::getStringWidth (font, text); }

void drawText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, const juce::Font& font, juce::Colour colour,
               juce::Justification just)
{
    auto f = font;
    const float width = textWidth (f, text);
    float fit = 1.0f;
    if (width > area.getWidth() && width > 0.0f)
    {
        fit = juce::jmax (0.6f, area.getWidth() / width);
        f = f.withHeight (f.getHeight() * fit);
    }
    g.setFont (f);
    g.setColour (colour);
    g.drawText (text, area, just, false);

    if (recording && text.isNotEmpty())
    {
        const float w = juce::jmin (area.getWidth(), textWidth (f, text));
        const float h = f.getHeight();
        float x = area.getX(), y = area.getY();
        if (just.testFlags (juce::Justification::horizontallyCentred))
            x = area.getCentreX() - w * 0.5f;
        else if (just.testFlags (juce::Justification::right))
            x = area.getRight() - w;
        if (just.testFlags (juce::Justification::verticallyCentred))
            y = area.getCentreY() - h * 0.5f;
        else if (just.testFlags (juce::Justification::bottom))
            y = area.getBottom() - h;
        // The ink: from the cap height to just under the baseline.
        const float baseline = y + f.getAscent();
        const juce::Rectangle<float> ink (x, baseline - f.getAscent() * 0.74f, w, f.getAscent() * 0.74f + f.getDescent() * 0.35f);
        textLog().push_back ({ scopeOwner, text, ink + scopeOffset, fit, g.getClipBounds().toFloat() + scopeOffset });
    }
}

//==============================================================================

std::vector<TextRecord>& textLog()
{
    static std::vector<TextRecord> log;
    return log;
}

std::vector<ShapeRecord>& shapeLog()
{
    static std::vector<ShapeRecord> log;
    return log;
}

std::vector<AreaRecord>& areaLog()
{
    static std::vector<AreaRecord> log;
    return log;
}

void recordShape (juce::Rectangle<float> localBox)
{
    if (recording)
        shapeLog().push_back ({ scopeOwner, localBox + scopeOffset });
}

void recordArea (juce::Rectangle<float> localBox, const juce::String& name, float margin)
{
    if (recording)
        areaLog().push_back ({ name, localBox + scopeOffset, margin });
}

LayoutScope::LayoutScope (const juce::Component* c, const juce::String& owner) : savedOffset (scopeOffset), savedOwner (scopeOwner)
{
    if (c != nullptr && layoutRoot != nullptr)
        scopeOffset = layoutRoot->getLocalPoint (c, juce::Point<float> {});
    scopeOwner = owner;
}

LayoutScope::~LayoutScope()
{
    scopeOffset = savedOffset;
    scopeOwner = savedOwner;
}

int checkLayout (juce::Component& root, juce::String& report)
{
    textLog().clear();
    shapeLog().clear();
    areaLog().clear();
    recording = true;
    layoutRoot = &root;
    const auto img = root.createComponentSnapshot (root.getLocalBounds(), true, 1.0f);
    recording = false;
    juce::ignoreUnused (img);

    int issues = 0;
    const auto& texts = textLog();
    const auto& shapes = shapeLog();
    const auto& areas = areaLog();
    const auto area = [] (juce::Rectangle<float> a, juce::Rectangle<float> b) {
        const auto i = a.getIntersection (b);
        return i.getWidth() * i.getHeight();
    };
    const auto where = [] (juce::Rectangle<float> r) { return "(" + juce::String (juce::roundToInt (r.getX())) + ", " + juce::String (juce::roundToInt (r.getY())) + ")"; };
    // Clear space between two boxes (0 when they touch or overlap).
    const auto gap = [] (juce::Rectangle<float> a, juce::Rectangle<float> b) {
        const float gx = juce::jmax (0.0f, a.getX() - b.getRight(), b.getX() - a.getRight());
        const float gy = juce::jmax (0.0f, a.getY() - b.getBottom(), b.getY() - a.getBottom());
        return std::hypot (gx, gy);
    };
    // Breathing room: text keeps 4 px from other text and other controls, controls keep 3 px from each other.
    constexpr float textRoom = 4.0f, bodyRoom = 3.0f;
    // Inside a section or a well, everything keeps that area's margin from its edges (the innermost area counts).
    const auto edgeCheck = [&] (juce::Rectangle<float> box, const juce::String& what) {
        const AreaRecord* in = nullptr;
        for (const auto& a : areas)
            if (a.box.contains (box.getCentre()) && (in == nullptr || a.box.getWidth() * a.box.getHeight() < in->box.getWidth() * in->box.getHeight()))
                in = &a;
        if (in != nullptr && ! in->box.reduced (in->margin).contains (box))
        {
            report << "EDGE      " << what << " sits closer than " << juce::roundToInt (in->margin) << " px to the edge of [" << in->name << "] " << where (box) << "\n";
            ++issues;
        }
    };
    for (size_t i = 0; i < texts.size(); ++i)
    {
        const auto& a = texts[i];
        if (a.fit < 0.97f)
        {
            report << "SQUEEZED  '" << a.text << "' [" << a.owner << "] set at " << juce::roundToInt (a.fit * 100.0f) << " % to fit " << where (a.box) << "\n";
            ++issues;
        }
        if (! a.visible.expanded (0.5f).contains (a.box))
        {
            report << "CLIPPED   '" << a.text << "' [" << a.owner << "] runs past the edge of its control " << where (a.box) << "\n";
            ++issues;
        }
        for (size_t j = i + 1; j < texts.size(); ++j)
        {
            const auto& b = texts[j];
            if (a.owner == b.owner)
                continue;
            if (area (a.box, b.box) > 2.0f)
            {
                report << "OVERLAP   text '" << a.text << "' [" << a.owner << "] and text '" << b.text << "' [" << b.owner << "] " << where (a.box) << "\n";
                ++issues;
            }
            else if (gap (a.box, b.box) < textRoom)
            {
                report << "TIGHT     text '" << a.text << "' [" << a.owner << "] and text '" << b.text << "' [" << b.owner << "] " << where (a.box) << "\n";
                ++issues;
            }
        }
        for (const auto& s : shapes)
        {
            if (a.owner == s.owner)
                continue;
            if (area (a.box, s.box) > 2.0f)
            {
                report << "OVERLAP   text '" << a.text << "' [" << a.owner << "] and the body of [" << s.owner << "] " << where (a.box) << "\n";
                ++issues;
            }
            else if (gap (a.box, s.box) < textRoom)
            {
                report << "TIGHT     text '" << a.text << "' [" << a.owner << "] and the body of [" << s.owner << "] " << where (a.box) << "\n";
                ++issues;
            }
        }
        edgeCheck (a.box, "text '" + a.text + "' [" + a.owner + "]");
    }
    for (size_t i = 0; i < shapes.size(); ++i)
    {
        for (size_t j = i + 1; j < shapes.size(); ++j)
        {
            if (shapes[i].owner == shapes[j].owner)
                continue;
            if (area (shapes[i].box.reduced (1.0f), shapes[j].box.reduced (1.0f)) > 2.0f)
            {
                report << "OVERLAP   body [" << shapes[i].owner << "] and body [" << shapes[j].owner << "] " << where (shapes[i].box) << "\n";
                ++issues;
            }
            else if (gap (shapes[i].box, shapes[j].box) < bodyRoom)
            {
                report << "TIGHT     body [" << shapes[i].owner << "] and body [" << shapes[j].owner << "] " << where (shapes[i].box) << "\n";
                ++issues;
            }
        }
        edgeCheck (shapes[i].box, "body [" + shapes[i].owner + "]");
    }
    report << juce::String (texts.size()) << " text boxes, " << juce::String (shapes.size()) << " control bodies checked: " << juce::String (issues)
           << " issue(s)\n";
    return issues;
}

//==============================================================================

void drawGlow (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour, float alpha)
{
    const auto& t = theme();
    alpha *= t.bloom;
    if (alpha <= 0.003f)
        return;
    if (t.neon)
        radius *= 1.15f;
    juce::Graphics::ScopedSaveState s (g);
    g.setOpacity (juce::jmin (1.0f, alpha));
    g.drawImage (glowSprite (colour), juce::Rectangle<float> (centre.x - radius, centre.y - radius, radius * 2.0f, radius * 2.0f),
                 juce::RectanglePlacement::stretchToFit);
}

void drawSoftShadow (juce::Graphics& g, juce::Rectangle<float> r, float corner, float alpha, float offsetY, float spread)
{
    const auto& t = theme();
    const float a = juce::jmin (0.9f, alpha * t.shadowStrength);
    for (int i = 5; i >= 1; --i)
    {
        const float e = spread * static_cast<float> (i) / 5.0f;
        g.setColour (t.shadow.withAlpha (a / 5.0f));
        g.fillRoundedRectangle (r.translated (0.0f, offsetY).expanded (e), corner + e);
    }
}

void drawSlab (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent, float stripRight)
{
    const auto& t = theme();
    constexpr float corner = knobart::plateCorner;
    const float front = knobart::plateFront();
    drawSoftShadow (g, r.withBottom (r.getBottom() + front), corner, 0.07f, 10.0f, 18.0f); // the plate stands off the desk
    // The plate, modelled (KnobArt.h): drawn pixel for pixel at the display's density, its front face under it.
    juce::SharedResourcePointer<ModelArt> art;
    const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto area = r.expanded (knobart::plateMargin).withTrimmedBottom (-knobart::plateFrontRoom);
    const int left = juce::roundToInt (area.getX() * scale), top = juce::roundToInt (area.getY() * scale);
    const auto picture = art->plate (juce::roundToInt (area.getRight() * scale) - left, juce::roundToInt (area.getBottom() * scale) - top, scale);
    if (picture.isValid())
    {
        g.setOpacity (1.0f);
        g.drawImageTransformed (picture, juce::AffineTransform::translation (static_cast<float> (left), static_cast<float> (top)).scaled (1.0f / scale));
    }
    else
    {
        g.setColour (t.slabTop);
        g.fillRoundedRectangle (r, corner);
    }
    {
        // Over the top face: the light high on it, falling off downward (the plate's colour to slabBottom).
        juce::Graphics::ScopedSaveState s (g);
        juce::Path face;
        face.addRoundedRectangle (r, corner);
        g.reduceClipRegion (face);
        const float fall = juce::jlimit (0.0f, 0.8f, 1.0f - t.slabBottom.getBrightness() / juce::jmax (0.01f, t.slabTop.getBrightness()));
        g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.0f), 0.0f, r.getY() + r.getHeight() * 0.25f,
                                                 juce::Colours::black.withAlpha (fall), 0.0f, r.getBottom(), false));
        g.fillRect (r);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (t.dark ? 0.04f : 0.3f), r.getCentreX(), r.getY(),
                                                 juce::Colours::white.withAlpha (0.0f), r.getCentreX(), r.getY() + juce::jmin (140.0f, r.getHeight() * 0.6f), false));
        g.fillRect (r);
    }
    if (t.neon)
    {
        // A tube of light all round the section: a wide faint bloom, a brighter halo, the tube, its white-hot core
        // along the top where the light is strongest.
        const auto tube = r.reduced (1.0f);
        g.setColour (accent.withAlpha (0.07f));
        g.drawRoundedRectangle (tube, corner, 9.0f);
        g.setColour (accent.withAlpha (0.18f));
        g.drawRoundedRectangle (tube, corner, 4.0f);
        g.setColour (accent.brighter (0.15f).withAlpha (0.95f));
        g.drawRoundedRectangle (tube, corner, 1.4f);
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.withHeight (corner * 2.0f).toNearestInt());
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.75f), 0.0f, r.getY(), juce::Colours::white.withAlpha (0.0f), 0.0f,
                                                 r.getY() + corner * 2.0f, false));
        g.drawRoundedRectangle (tube, corner, 0.6f);
    }
    // A screw in each corner, each turned its own way.
    g.setOpacity (1.0f);
    for (int k = 0; k < 4; ++k)
    {
        const float in = knobart::screwInset, half = 0.5f * knobart::screwPicture;
        const juce::Point<float> at (k % 2 == 0 ? r.getX() + in : r.getRight() - in, k < 2 ? r.getY() + in : r.getBottom() - in);
        const int turn = (juce::roundToInt (at.x * 7.0f + at.y * 13.0f) % knobart::screwFrames + knobart::screwFrames) % knobart::screwFrames;
        const auto head = art->screw (turn, scale);
        if (head.isValid())
            g.drawImageTransformed (head, juce::AffineTransform::scale (1.0f / scale).translated (at.x - half, at.y - half));
    }
    if (recording)
        areaLog().push_back ({ "section " + (title.isEmpty() ? juce::String ("strip") : title), r + scopeOffset, 12.0f });
    if (title.isEmpty())
        return;

    LayoutScope scope (nullptr, "section " + title);
    const juce::Point<float> led (r.getX() + 24.0f, r.getY() + 24.5f);
    drawGlow (g, led, 11.0f, accent, t.dark ? 0.85f : 0.55f);
    g.setColour (accent);
    g.fillEllipse (led.x - 3.5f, led.y - 3.5f, 7.0f, 7.0f);
    g.setColour (juce::Colours::white.withAlpha (0.75f));
    g.fillEllipse (led.x - 1.3f, led.y - 1.6f, 2.6f, 2.6f);

    const auto font = Fonts::jost (13.0f, true, 0.2f);
    drawText (g, title, { r.getX() + 37.0f, r.getY() + 15.5f, r.getWidth() - 60.0f, 18.0f }, font, t.ink, juce::Justification::centredLeft);
    const float x0 = r.getX() + 37.0f + textWidth (font, title) + 12.0f;
    const float x1 = stripRight > 0.0f ? stripRight : r.getRight() - 22.0f;
    if (x1 - x0 > 30.0f)
    {
        const float y = r.getY() + 24.5f;
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (t.dark ? 0.22f : 0.14f), x0, y, accent.withAlpha (0.0f), x1, y, false));
        g.fillRoundedRectangle (x0, y - 2.5f, x1 - x0, 5.0f, 2.5f);
        g.setGradientFill (juce::ColourGradient (accent.withAlpha (t.dark ? 0.9f : 0.7f), x0, y, accent.withAlpha (0.0f), x1, y, false));
        g.fillRect (x0, y - 0.6f, x1 - x0, 1.2f);
    }
}

namespace
{
// A tube of light along a line (NEON), as drawSlab lights a section's edge.
void drawTube (juce::Graphics& g, juce::Line<float> line, juce::Colour c, float strength)
{
    g.setColour (c.withAlpha (0.06f * strength));
    g.drawLine (line, 9.0f);
    g.setColour (c.withAlpha (0.16f * strength));
    g.drawLine (line, 4.0f);
    g.setColour (c.brighter (0.15f).withAlpha (0.9f * strength));
    g.drawLine (line, 1.4f);
}

// A level's front edge, from `edge` (its rounded top, catching the light) down its front face to `foot`: the face looks
// at the player, away from the studio's lights (darker toward its foot). The edge is the plates' bare metal (NEON: a
// tube); `accent`: a light along the middle of the edge, as the header's rule had.
void drawLevelEdge (juce::Graphics& g, float edge, float foot, bool accent)
{
    const auto& t = theme();
    const float w = knobart::caseWidth;
    g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.45f : 0.10f), 0.0f, edge, t.shadow.withAlpha (t.dark ? 0.78f : 0.22f), 0.0f, foot, false));
    g.fillRect (0.0f, edge, w, foot - edge);
    g.setColour (t.shadow.withAlpha (t.dark ? 0.85f : 0.25f));
    g.fillRect (0.0f, foot - 0.8f, w, 0.8f);
    if (t.neon)
    {
        drawTube (g, { 0.0f, edge - 0.6f, w, edge - 0.6f }, accent ? t.orange : t.cobalt, accent ? 0.8f : 0.55f);
        return;
    }
    const auto c = t.slabRim.withAlpha (1.0f);
    g.setGradientFill (juce::ColourGradient (c.withAlpha (0.0f), 0.0f, edge - 2.4f, c.withAlpha (0.5f), 0.0f, edge - 0.6f, false));
    g.fillRect (0.0f, edge - 2.4f, w, 1.8f);
    g.setColour (c.withAlpha (0.22f));
    g.fillRect (0.0f, edge - 0.6f, w, 1.0f);
    if (accent)
    {
        juce::ColourGradient line (t.orange.withAlpha (0.0f), 0.0f, 0.0f, t.orange.withAlpha (0.0f), w, 0.0f, false);
        line.addColour (0.5, t.orange.withAlpha (t.dark ? 0.75f : 0.55f));
        g.setGradientFill (line);
        g.fillRect (0.0f, edge - 1.4f, w, 1.0f);
    }
}
} // namespace

void drawCaseStep (juce::Graphics& g)
{
    const auto& t = theme();
    const float w = knobart::caseWidth, h = knobart::caseHeight;
    // The back rail (the header on it): higher, nearer the studio's light.
    g.setColour (juce::Colours::white.withAlpha (t.dark ? 0.022f : 0.12f));
    g.fillRect (0.0f, 0.0f, w, knobart::backRow);
    drawLevelEdge (g, knobart::backRow, knobart::backRow + knobart::backFace(), true);
    // The strip's deck: lower than the panel, under its edge, a little darker.
    const float edge = knobart::stepRow, foot = edge + knobart::stepFace();
    g.setColour (t.shadow.withAlpha (t.dark ? 0.18f : 0.05f));
    g.fillRect (0.0f, foot, w, h - foot);
    drawLevelEdge (g, edge, foot, false);
}

void drawCaseShadow (juce::Graphics& g)
{
    // A higher level's shadow falls a little way toward the player: the back rail's across the panel (and the top of
    // its sections), the panel's across the strip.
    const auto& t = theme();
    for (const float foot : { knobart::backRow + knobart::backFace(), knobart::stepRow + knobart::stepFace() })
    {
        const float reach = foot < 500.0f ? 14.0f : 18.0f;
        g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.5f : 0.14f), 0.0f, foot, t.shadow.withAlpha (0.0f), 0.0f, foot + reach, false));
        g.fillRect (0.0f, foot, knobart::caseWidth, reach);
    }
}

void drawCaseCheeks (juce::Graphics& g)
{
    const auto& t = theme();
    juce::SharedResourcePointer<ModelArt> art;
    const float scale = juce::jlimit (1.0f, 4.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const float w = knobart::caseWidth, h = knobart::caseHeight;
    for (const bool right : { false, true })
    {
        {
            // For the layout check: the cheek, from the window's edge to its inner wall's foot, covers what is under it.
            LayoutScope scope (nullptr, right ? "case cheek right" : "case cheek left");
            recordShape ({ right ? w - knobart::cheekFoot : 0.0f, 0.0f, knobart::cheekFoot, h });
        }
        // The room round the instrument, where the cheeks close in toward the back.
        const float room = knobart::cheekFoot - knobart::cheekTop + 2.0f;
        g.setGradientFill (juce::ColourGradient (t.deskBottom.darker (0.6f), 0.0f, 0.0f, juce::Colours::black, 0.0f, h, false));
        g.fillRect (right ? w - room : 0.0f, 0.0f, room, h);
        const auto picture = art->cheek (right, scale);
        if (! picture.isValid())
            continue;
        const float left = right ? std::round ((w - knobart::cheekPicture) * scale) : 0.0f;
        g.setOpacity (1.0f);
        g.drawImageTransformed (picture, juce::AffineTransform::translation (left, 0.0f).scaled (1.0f / scale));
        if (t.neon)
        {
            // NEON: a tube along each cheek's inner top edge, its colour's light on the panel beside it.
            const float top = knobart::cheekInnerTopAt (0.0f) - 1.0f, bottom = knobart::cheekInnerTopAt (h) - 1.0f;
            drawTube (g, right ? juce::Line<float> (w - top, 0.0f, w - bottom, h) : juce::Line<float> (top, 0.0f, bottom, h), t.orange, 0.7f);
        }
    }
}

void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float corner, const juce::String& title, juce::Colour accent)
{
    const auto& t = theme();
    g.setColour (t.well);
    g.fillRoundedRectangle (r, corner);
    {
        juce::Graphics::ScopedSaveState s (g);
        juce::Path p;
        p.addRoundedRectangle (r, corner);
        g.reduceClipRegion (p);
        // Carved in: shade under the top edge, light along the bottom.
        g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.55f : 0.09f), 0.0f, r.getY(), t.shadow.withAlpha (0.0f), 0.0f,
                                                 r.getY() + 12.0f, false));
        g.fillRect (r.withHeight (12.0f));
        g.setColour (t.shadow.withAlpha (t.dark ? 0.5f : 0.07f));
        g.drawRoundedRectangle (r.translated (0.0f, 0.6f).reduced (0.4f), corner, 1.0f);
        g.setColour (t.wellEdge.withAlpha (t.neon ? 0.35f : (t.dark ? 0.08f : 0.95f)));
        g.drawRoundedRectangle (r.translated (0.0f, -0.8f).reduced (0.4f).withTrimmedTop (-1.6f), corner, 1.0f);
    }
    if (title.isEmpty())
        return; // a control's own groove, not an area of the layout
    if (t.neon)
    {
        g.setColour (accent.withAlpha (0.35f));
        g.drawRoundedRectangle (r.reduced (0.5f), corner, 1.0f);
    }
    if (recording)
        areaLog().push_back ({ "group " + title, r + scopeOffset, 8.0f });
    LayoutScope scope (nullptr, "group " + title);
    const juce::Point<float> led (r.getX() + 15.0f, r.getY() + 18.5f);
    drawGlow (g, led, 8.0f, accent, t.dark ? 0.8f : 0.5f);
    g.setColour (accent);
    g.fillEllipse (led.x - 2.6f, led.y - 2.6f, 5.2f, 5.2f);
    drawText (g, title, { r.getX() + 25.0f, r.getY() + 10.0f, r.getWidth() - 36.0f, 17.0f }, Fonts::jost (10.5f, true, 0.2f), t.label,
              juce::Justification::centredLeft);
}

void drawScreen (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    const auto& t = theme();
    // Set into the surface: shade above, light below.
    g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.8f : 0.25f), 0.0f, r.getY() - 2.0f,
                                             t.dark ? C (0x18ffffff) : juce::Colours::white, 0.0f, r.getBottom() + 2.0f, false));
    g.fillRoundedRectangle (r.expanded (1.6f), corner + 1.6f);
    g.setGradientFill (juce::ColourGradient (t.screenTop, 0.0f, r.getY(), t.screenBottom, 0.0f, r.getBottom(), false));
    g.fillRoundedRectangle (r, corner);
    juce::Graphics::ScopedSaveState s (g);
    juce::Path p;
    p.addRoundedRectangle (r, corner);
    g.reduceClipRegion (p);
    g.setGradientFill (juce::ColourGradient (juce::Colours::black.withAlpha (0.55f), 0.0f, r.getY(), juce::Colours::black.withAlpha (0.0f), 0.0f,
                                             r.getY() + 9.0f, false));
    g.fillRect (r.withHeight (9.0f));
}

void drawScreenGlass (juce::Graphics& g, juce::Rectangle<float> r, float corner)
{
    juce::Graphics::ScopedSaveState s (g);
    juce::Path p;
    p.addRoundedRectangle (r, corner);
    g.reduceClipRegion (p);
    juce::Path sheen;
    sheen.startNewSubPath (r.getX(), r.getY());
    sheen.lineTo (r.getX() + r.getWidth() * 0.46f, r.getY());
    sheen.lineTo (r.getX() + r.getWidth() * 0.30f, r.getBottom());
    sheen.lineTo (r.getX(), r.getBottom());
    sheen.closeSubPath();
    g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.055f), r.getX(), r.getY(), juce::Colours::white.withAlpha (0.0f),
                                             r.getX() + r.getWidth() * 0.46f, r.getBottom(), false));
    g.fillPath (sheen);
    g.setColour (juce::Colours::white.withAlpha (0.13f));
    g.fillRect (r.getX() + corner, r.getY() + 0.5f, r.getWidth() - corner * 2.0f, 1.0f);
}

void drawCaption (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Justification just)
{
    LayoutScope scope (nullptr, "caption " + text);
    drawText (g, text, r, Fonts::jost (8.5f, true, 0.24f), theme().caption, just);
}

void drawControlName (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r)
{
    LayoutScope scope (nullptr, "caption " + text);
    drawText (g, text, r, Fonts::jost (8.5f, true, 0.08f), theme().label, juce::Justification::centredTop);
}

void drawNote (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r)
{
    g.setFont (Fonts::jost (10.0f, false, 0.02f));
    g.setColour (theme().caption);
    g.drawFittedText (text, r.toNearestInt(), juce::Justification::topLeft, 8, 1.0f);
    if (recording)
    {
        juce::GlyphArrangement ga;
        ga.addFittedText (Fonts::jost (10.0f, false, 0.02f), text, r.getX(), r.getY(), r.getWidth(), r.getHeight(), juce::Justification::topLeft, 8, 1.0f);
        LayoutScope scope (nullptr, "note");
        // Visible: the note's own box (drawFittedText ends a note that runs longer with an ellipsis). The ink only: a space
        // that ends a wrapped line may sit past the edge without showing.
        textLog().push_back ({ "note", text.substring (0, 24) + "...", ga.getBoundingBox (0, -1, false) + scopeOffset, 1.0f,
                               r.getIntersection (g.getClipBounds().toFloat()) + scopeOffset });
    }
}

float drawAugurLogo (juce::Graphics& g, float x, float y)
{
    const auto& t = theme();
    LayoutScope scope (nullptr, "logo");
    const float baseline = y + 42.0f;
    const auto word = Fonts::light (38.0f, 0.34f);
    g.setFont (word);
    g.setColour (t.ink);
    g.drawSingleLineText ("AUGUR", juce::roundToInt (x), juce::roundToInt (baseline));
    const float trailing = word.getExtraKerningFactor() * word.getHeight();
    const float wWord = textWidth (word, "AUGUR") - trailing;
    const float dashX = x + wWord + 9.0f;
    drawGlow (g, { dashX + 6.5f, baseline - 12.0f }, 14.0f, t.orange, t.dark ? 0.7f : 0.35f);
    g.setColour (t.orange);
    g.fillRoundedRectangle (dashX, baseline - 13.0f, 13.0f, 2.0f, 1.0f);
    const float fiveX = dashX + 21.0f;
    g.setFont (word);
    g.drawSingleLineText ("5", juce::roundToInt (fiveX), juce::roundToInt (baseline));
    const float wFive = textWidth (word, "5") - trailing;
    const auto model = Fonts::michroma (10.0f, 0.3f);
    g.setColour (t.cobalt);
    g.setFont (model);
    const float modelX = fiveX + wFive + 14.0f;
    g.drawSingleLineText ("3340", juce::roundToInt (modelX), juce::roundToInt (baseline));
    const float right = modelX + textWidth (model, "3340");
    drawText (g, juce::String::fromUTF8 ("ANALOG MODELING  \xc2\xb7  5-VOICE POLYSYNTH"), { x + 2.0f, baseline + 10.0f, right - x, 12.0f },
              Fonts::jost (8.5f, false, 0.28f), t.caption, juce::Justification::centredLeft);
    return right - x;
}

void drawBrand (juce::Graphics& g, juce::Rectangle<float> area, bool stacked, juce::RectanglePlacement placement)
{
    using namespace AugurBinary;
    static auto hLight = loadSvg (tonallablogohorizontallightbg_svg, tonallablogohorizontallightbg_svgSize);
    static auto hDark = loadSvg (tonallablogohorizontaldarkbg_svg, tonallablogohorizontaldarkbg_svgSize);
    static auto sLight = loadSvg (tonallablogostackedlightbg_svg, tonallablogostackedlightbg_svgSize);
    static auto sDark = loadSvg (tonallablogostackeddarkbg_svg, tonallablogostackeddarkbg_svgSize);
    auto* d = stacked ? (isDark() ? sDark.get() : sLight.get()) : (isDark() ? hDark.get() : hLight.get());
    if (d != nullptr)
        d->drawWithin (g, area, placement, 1.0f);
}

// The modelled parts' pictures (KnobArt.h), brought to the display's density.
juce::Image areaScaled (const juce::Image& source, juce::Rectangle<int> area, int width, int height)
{
    width = juce::jmax (1, width);
    height = juce::jmax (1, height);
    if (width >= area.getWidth() || height >= area.getHeight())
        return juce::SoftwareImageType().convert (source.getClippedImage (area).rescaled (width, height, juce::Graphics::highResamplingQuality));
    // Each pixel the average of the pixels it covers (premultiplied).
    juce::Image out (juce::Image::ARGB, width, height, true, juce::SoftwareImageType());
    const juce::Image::BitmapData in (source, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData result (out, juce::Image::BitmapData::writeOnly);
    const double kx = static_cast<double> (area.getWidth()) / width, ky = static_cast<double> (area.getHeight()) / height;
    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const double x0 = x * kx, x1 = (x + 1) * kx, y0 = y * ky, y1 = (y + 1) * ky;
            double sum[4] {};
            for (int sy = static_cast<int> (y0); sy < juce::jmin (area.getHeight(), static_cast<int> (std::ceil (y1))); ++sy)
            {
                const double wy = juce::jmin (y1, sy + 1.0) - juce::jmax (y0, static_cast<double> (sy));
                for (int sx = static_cast<int> (x0); sx < juce::jmin (area.getWidth(), static_cast<int> (std::ceil (x1))); ++sx)
                {
                    const double w = wy * (juce::jmin (x1, sx + 1.0) - juce::jmax (x0, static_cast<double> (sx)));
                    const auto* px = reinterpret_cast<const juce::PixelARGB*> (in.getPixelPointer (area.getX() + sx, area.getY() + sy));
                    sum[0] += w * px->getAlpha();
                    sum[1] += w * px->getRed();
                    sum[2] += w * px->getGreen();
                    sum[3] += w * px->getBlue();
                }
            }
            const double n = kx * ky;
            const auto byte = [n] (double v) { return static_cast<juce::uint8> (juce::jlimit (0, 255, juce::roundToInt (v / n))); };
            reinterpret_cast<juce::PixelARGB*> (result.getPixelPointer (x, y))->setARGB (byte (sum[0]), byte (sum[1]), byte (sum[2]), byte (sum[3]));
        }
    return out;
}

namespace
{
// A picture's area fitted to width x height by repeating its row cutY and its column cutX (or leaving out rows and
// columns round them): the modelled corners and edges keep their shape, the uniform middle takes the size.
juce::Image stretched (const juce::Image& source, juce::Rectangle<int> area, int cutX, int cutY, int width, int height)
{
    const auto map = [] (int i, int n, int cut, int size) {
        if (size >= n)
            return i < cut ? i : (i < cut + size - n ? cut : i - (size - n));
        const int k = n - size, h0 = juce::jmax (0, cut - k / 2);
        return i < h0 ? i : juce::jmin (n - 1, i + k);
    };
    juce::Image out (juce::Image::ARGB, juce::jmax (1, width), juce::jmax (1, height), false, juce::SoftwareImageType());
    const juce::Image::BitmapData in (source, juce::Image::BitmapData::readOnly);
    juce::Image::BitmapData to (out, juce::Image::BitmapData::writeOnly);
    std::vector<int> columns (static_cast<size_t> (out.getWidth()));
    for (int x = 0; x < out.getWidth(); ++x)
        columns[static_cast<size_t> (x)] = area.getX() + map (x, area.getWidth(), cutX, out.getWidth());
    for (int y = 0; y < out.getHeight(); ++y)
    {
        const int sy = area.getY() + map (y, area.getHeight(), cutY, out.getHeight());
        const auto* line = reinterpret_cast<const juce::uint32*> (in.getLinePointer (sy));
        auto* dest = reinterpret_cast<juce::uint32*> (to.getLinePointer (y));
        for (int x = 0; x < out.getWidth(); ++x)
            dest[x] = line[columns[static_cast<size_t> (x)]];
    }
    return out;
}

juce::String sizeKey (const char* kind, int a, int b, int c, float scale)
{
    return juce::String (kind) + " " + themeName (themeId()) + " " + juce::String (a) + " " + juce::String (b) + " " + juce::String (c) + " "
           + juce::String (scale, 3);
}
} // namespace

const juce::Image& ModelArt::source (const char* kind)
{
    const auto name = juce::String (kind) + "_" + juce::String (themeName (themeId())).toLowerCase() + "_png";
    auto& image = decoded[name];
    if (! image.isValid())
    {
        int size = 0;
        if (const auto* data = AugurBinary::getNamedResource (name.toRawUTF8(), size); data != nullptr)
            image = juce::SoftwareImageType().convert (juce::ImageFileFormat::loadFrom (data, static_cast<size_t> (size)).convertedToFormat (juce::Image::ARGB));
    }
    return image;
}

juce::Image ModelArt::key (bool down, int width, int height, float scale)
{
    const auto id = sizeKey ("key", down ? 1 : 0, width, height, scale);
    if (auto found = fitted.find (id); found != fitted.end())
        return found->second;
    const auto& pictures = source ("key");
    if (! pictures.isValid())
        return {};
    // Fitted at the pictures' own density, then brought to the display's.
    const int side = pictures.getHeight(), ps = knobart::pictureScale;
    const auto big = stretched (pictures, { down ? side : 0, 0, side, side }, side / 2, juce::roundToInt (knobart::keyCutRow() * static_cast<float> (ps)),
                                width * ps, height * ps);
    auto image = juce::NativeImageType().convert (
        areaScaled (big, big.getBounds(), juce::roundToInt (static_cast<float> (width) * scale), juce::roundToInt (static_cast<float> (height) * scale)));
    return fitted.emplace (id, image).first->second;
}

juce::Image ModelArt::plate (int width, int height, float scale)
{
    const auto id = sizeKey ("plate", 0, 0, 0, scale);
    auto found = fitted.find (id);
    if (found == fitted.end())
    {
        const auto& picture = source ("plate");
        if (! picture.isValid())
            return {};
        const float k = scale / static_cast<float> (knobart::pictureScale);
        found = fitted.emplace (id, areaScaled (picture, picture.getBounds(), juce::roundToInt (static_cast<float> (picture.getWidth()) * k),
                                                juce::roundToInt (static_cast<float> (picture.getHeight()) * k)))
                    .first;
    }
    const auto& small = found->second;
    return stretched (small, small.getBounds(), small.getWidth() / 2, juce::roundToInt (knobart::plateCutRow() * scale), width, height);
}

juce::Image ModelArt::screw (int turn, float scale)
{
    turn = juce::jlimit (0, knobart::screwFrames - 1, turn);
    const auto id = sizeKey ("screw", turn, 0, 0, scale);
    if (auto found = fitted.find (id); found != fitted.end())
        return found->second;
    const auto& strip = source ("screw");
    if (! strip.isValid())
        return {};
    const int side = strip.getHeight(), px = juce::roundToInt (knobart::screwPicture * scale);
    return fitted.emplace (id, juce::NativeImageType().convert (areaScaled (strip, { turn * side, 0, side, side }, px, px))).first->second;
}

juce::Image ModelArt::fader (float scale)
{
    const auto id = sizeKey ("fader", 0, 0, 0, scale);
    if (auto found = fitted.find (id); found != fitted.end())
        return found->second;
    const auto& picture = source ("fader");
    if (! picture.isValid())
        return {};
    const int px = juce::roundToInt (knobart::faderPicture * scale);
    return fitted.emplace (id, juce::NativeImageType().convert (areaScaled (picture, picture.getBounds(), px, px))).first->second;
}

juce::Image ModelArt::cheek (bool right, float scale)
{
    const auto id = sizeKey ("cheek", right ? 1 : 0, 0, 0, scale);
    if (auto found = fitted.find (id); found != fitted.end())
        return found->second;
    const auto& both = source ("cheek");
    if (! both.isValid())
        return {};
    const int w = both.getWidth() / 2;
    return fitted
        .emplace (id, juce::NativeImageType().convert (areaScaled (both, { right ? w : 0, 0, w, both.getHeight() }, juce::roundToInt (knobart::cheekPicture * scale),
                                                                   juce::roundToInt (knobart::caseHeight * scale))))
        .first->second;
}

void PixelCache::draw (juce::Graphics& g, juce::Point<float> at, int width, int height, const std::function<void (juce::Graphics&)>& paint)
{
    if (recording)
    {
        // The layout check records what is drawn: draw it, do not copy a cached picture.
        juce::Graphics::ScopedSaveState s (g);
        g.addTransform (juce::AffineTransform::translation (at));
        paint (g);
        return;
    }
    const float s = g.getInternalContext().getPhysicalPixelScaleFactor();
    const int key = static_cast<int> (themeId());
    if (! image.isValid() || scale != s || themeKey != key || w != width || h != height)
    {
        image = juce::Image (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (static_cast<float> (width) * s)),
                             juce::jmax (1, juce::roundToInt (static_cast<float> (height) * s)), true);
        juce::Graphics cg (image);
        cg.addTransform (juce::AffineTransform::scale (s));
        paint (cg);
        scale = s;
        themeKey = key;
        w = width;
        h = height;
    }
    g.drawImageTransformed (image, juce::AffineTransform::scale (1.0f / s).translated (at.x, at.y), false);
}

//==============================================================================

void Spring::step (float dt, float response, float damping)
{
    const float omega = juce::MathConstants<float>::twoPi / juce::jmax (0.02f, response);
    const int n = juce::jmax (1, static_cast<int> (std::ceil (dt * omega / 0.5f)));
    const float h = dt / static_cast<float> (n);
    for (int i = 0; i < n; ++i)
    {
        const float a = -omega * omega * (value - target) - 2.0f * damping * omega * velocity;
        velocity += a * h;
        value += velocity * h;
    }
    if (! moving())
        snap (target);
}

bool Spring::moving() const noexcept { return std::abs (value - target) > 1.0e-4f || std::abs (velocity) > 1.0e-3f; }

} // namespace augur5::spatial
