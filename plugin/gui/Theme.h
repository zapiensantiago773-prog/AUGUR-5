#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// AUGUR-5's panel in three skins (the TONAL LAB series layout of MANTIS-37 and PYTHIA 32: header with the preset bar
// and tabs, the tab pages, and the performance strip with the horizon at the bottom):
//   LIGHT     - the instrument's own look, flat: white sections on a cool grey desk, ink type and the TONAL LAB
//               brand's colours (sun orange, cobalt); solid switches, ring knobs (style::flat);
//   NEON      - the series' night skin: blue-black glass under sodium lamps; every section's edge is a lit tube in
//               its colour (sodium amber, turquoise, electric red), and arcs, LEDs and the horizon glow;
//   IMPERIAL  - the augur's purple: near-black wine lacquer with a gloss, double gold rules with Art Deco cut corners,
//               an engine-turned sunburst rising from the horizon's sun, gold-rimmed knobs, ivory and ebony keys.
// Every colour the GUI paints comes from here. A skin is a user preference shared by every AUGUR-5 window (kept in
// <app data>/TONAL LAB/AUGUR-5/settings.xml): applying one rewrites these values (message thread) and the editors
// rebuild themselves, so controls that keep a colour pick up the new one.
namespace augur5::ui
{

enum class Skin
{
    Light,
    Neon,
    Imperial
};
inline constexpr int numSkins = 3;

// The values below are LIGHT's; applySkin() rewrites them.
namespace colours
{
    // Surfaces
    inline juce::Colour background { 0xffe9ebee };     // the desk around the sections
    inline juce::Colour deskTop { 0xfff2f3f5 };        // the desk's gradient, top
    inline juce::Colour panelTop { 0xffffffff };
    inline juce::Colour panelBottom { 0xffffffff };
    inline juce::Colour panelBorder { 0xffdcdfe4 };
    inline juce::Colour subPanel { 0xfff5f6f8 };
    inline juce::Colour subPanelBorder { 0xffe8eaee };
    inline juce::Colour field { 0xffffffff };
    inline juce::Colour fieldBorder { 0xffd3d7dd };
    inline juce::Colour hairline { 0xffe7e9ed };
    inline juce::Colour surface { 0xffffffff };        // button faces, badges, the preset box, overlay cards
    inline juce::Colour surfaceShade { 0xfff1f3f5 };   // plain text buttons
    inline juce::Colour popup { 0xffffffff };          // menus and alert windows
    inline juce::Colour tooltip { 0xff14161b };        // tooltips and value bubbles
    inline juce::Colour tooltipText { 0xfff4f5f7 };
    inline juce::Colour shadow { 0xff0e1420 };         // drop shadows (their strength: style::shadow)

    // Type
    inline juce::Colour title { 0xff14161b };
    inline juce::Colour subTitle { 0xff1f2228 };
    inline juce::Colour text { 0xff14161b };
    inline juce::Colour label { 0xff2c3036 };
    inline juce::Colour captionLight { 0xff5e636b };
    inline juce::Colour caption { 0xff6b717a };
    inline juce::Colour headerButton { 0xff4a4f57 };
    inline juce::Colour icon { 0xff3a3f47 };

    // Accents
    inline juce::Colour accent { 0xffd96a1c };   // sun orange (the TONAL LAB brand)
    inline juce::Colour slate { 0xff3a6fd8 };    // cobalt (the brand's night blue)
    inline juce::Colour sage { 0xff178270 };     // teal green
    inline juce::Colour plum { 0xff7b61d9 };     // violet
    inline juce::Colour amber { 0xffc98a12 };    // tape amber
    inline juce::Colour ink { 0xff14161b };

    // Controls
    inline juce::Colour led { 0xffe07b26 };
    inline juce::Colour ledOff { 0xffd5d9df };
    inline juce::Colour ledText { 0xffa9500f };
    inline juce::Colour pointer { 0xff14161b };
    inline juce::Colour tickMajor { 0xff9ea3ab };
    inline juce::Colour tickMinor { 0xffdfe2e6 };
    inline juce::Colour knobBody { 0xffffffff };
    inline juce::Colour knobEdge { 0xffd0d4da };
    inline juce::Colour knobFace { 0xffffffff };       // the turned face's gradient, lit side
    inline juce::Colour knobFaceShade { 0xfff2f4f6 };  // ... and far side
    inline juce::Colour knobRing { 0xffeef0f3 };       // the cap's inner ring
    inline juce::Colour thumb { 0xffffffff };          // fader and slider thumbs
    inline juce::Colour wheelEdge { 0xffe3e6ea };      // the wheels' rolled edges (centre: surface)
    inline juce::Colour keyWhite { 0xffffffff };
    inline juce::Colour keyWhiteShade { 0xfff1f3f5 };
    inline juce::Colour keyWhiteDown { 0xfffbe3d0 };
    inline juce::Colour keyWhiteDownShade { 0xfff4c9a6 };
    inline juce::Colour keyBlack { 0xff2a2d33 };
    inline juce::Colour keyBlackShade { 0xff14161b };
    inline juce::Colour idText { 0xff3a6fd8 };

    // The horizon
    inline juce::Colour skyTop { 0xffffffff };
    inline juce::Colour skyLow { 0xfff0f2f5 };
    inline juce::Colour groundTop { 0xfffcfcfd };
    inline juce::Colour groundLow { 0xffeef0f3 };
    inline juce::Colour sunHigh { 0xfffdf0e4 };
    inline juce::Colour sunLow { 0xfff7c49a };
    inline juce::Colour ridge { 0xf7ffffff };          // the ridges' fill, top (towards groundLow)
} // namespace colours

// What a skin changes besides colours.
namespace style
{
    inline bool dark = false;       // a dark skin: the TONAL LAB logos for a dark background, light ribs on the wheels
    inline bool glow = false;       // NEON: section edges are lit tubes; value arcs, LEDs and marks give light
    inline bool gilded = false;     // IMPERIAL: lacquer gloss, double gold rules, the sunburst on the desk
    inline float shadow = 1.0f;     // drop-shadow strength (deeper on the dark skins)
    inline bool flat = true;        // LIGHT: flat cards, ring knobs, switches filled solid when on
} // namespace style

Skin currentSkin() noexcept;
const char* skinName (Skin) noexcept; // "LIGHT", "NEON", "IMPERIAL"
void applySkin (Skin);                // message thread; open editors must rebuild afterwards
Skin loadSavedSkin();                 // the user's choice (LIGHT when none was saved)
void saveSkin (Skin);

// A drop shadow of the given strength in the current skin.
inline juce::Colour shade (float alpha) { return colours::shadow.withAlpha (alpha * style::shadow); }
// Text in a section colour, set off from the surface it sits on: darker on LIGHT, brighter on the dark skins.
juce::Colour lit (juce::Colour c, float amount);

// Embedded OFL fonts: Jost (UI; Light for large titles), Michroma (logo), JetBrains Mono (values / ids).
struct Fonts
{
    static juce::Font jost (float px, bool medium = false, float trackingEm = 0.0f);
    static juce::Font light (float px, float trackingEm = 0.0f);
    static juce::Font michroma (float px, float trackingEm = 0.0f);
    static juce::Font mono (float px);
};

// Draws text with CSS-like letter spacing; text wider than its area is scaled down to fit (never cut).
void drawTracked (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, const juce::Font& font,
                  juce::Colour colour, juce::Justification just);

// SVG path data, parsed once per call site.
juce::Path svgPath (const char* data);

// Shared panel painting.
void drawSection (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent);
void drawSubSection (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent);
void drawCaption (juce::Graphics& g, const juce::String& text, float x, float y, float w = 220.0f, juce::Colour colour = colours::caption);
void drawNote (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r);
void drawLedDot (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour colour, float intensity);
// IMPERIAL's sunburst on the desk, rising from the horizon's sun (nothing in the other skins). It is drawn once into
// the cache and then only copied; the window owns the cache, so it is released with the window (D-055).
struct DeskPatternCache
{
    juce::Image mask;
    float scale = 0.0f;
    juce::Rectangle<float> area;
    juce::Point<float> sun;
};
void drawDeskPattern (juce::Graphics& g, juce::Rectangle<float> r, juce::Point<float> sun, DeskPatternCache& cache);
// The skin's frame over a card's edge: NEON's lit tube, IMPERIAL's inner gold rule (nothing on LIGHT).
void drawCardFrame (juce::Graphics& g, juce::Rectangle<float> r, float corner, juce::Colour accent);

// The AUGUR-5 name, type only (as MANTIS-37's): "AUGUR-5" + "3340" + subtitle; (x, y) = top left; height ~ 70 * scale.
// Returns its width.
float drawAugurLogo (juce::Graphics& g, float x, float y, float scale = 1.0f, bool withSubtitle = true);

// The maker's brand (plugin/resources/brand/tonal_lab, the TONAL LAB logo kit), as in MANTIS-37 and PYTHIA 32: the
// horizontal lockup in the header's corner, the stacked one as the maker's plate of the performance strip. LIGHT uses the
// light-background "brand" colouring (its sun runs from dusk orange to night blue, like AUGUR's orange and cobalt);
// NEON and IMPERIAL the dark-background one.
enum class TonalLabLogo
{
    horizontal, // sun + TONAL LAB / INSTRUMENTS, side by side
    stacked,    // sun above TONAL LAB / INSTRUMENTS
    mark        // the sun on the horizon alone
};
void drawTonalLabLogo (juce::Graphics& g, juce::Rectangle<float> area, TonalLabLogo which,
                       juce::RectanglePlacement placement = juce::RectanglePlacement::centred, float opacity = 1.0f);

// "IDs" mode: labels show parameter IDs instead of names (automation lookup).
inline bool showIds = false;

} // namespace augur5::ui
