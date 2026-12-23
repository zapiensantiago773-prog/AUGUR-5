#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <map>
#include <vector>

// AUGUR-5's interface: the look of a 3D, light-emitting panel (from the design model in tools/design_lab), in three
// themes: WHITE (ceramic and daylight), DARK (graphite and a night sea) and NEON (black glass, every section edged with
// a lit tube, the horizon a neon sunset). Controls are lit objects: ceramic domes in recessed wells with LED rings,
// keys that light up from inside, dark glass screens.
namespace augur5::spatial
{

//==============================================================================
// Theme

enum class ThemeId
{
    white,
    dark,
    neon
};
inline constexpr int numThemes = 3;
const char* themeName (ThemeId) noexcept; // "WHITE", "DARK", "NEON"

struct Theme
{
    ThemeId id = ThemeId::white;
    bool dark = false;  // dark surfaces (DARK and NEON)
    bool neon = false;  // NEON: lit tubes on the section edges, stronger bloom everywhere
    float bloom = 1.0f; // scales every glow
    juce::Colour deskTop, deskBottom, deskGlow, deskGlow2;
    juce::Colour slabTop, slabBottom, slabRim, slabEdge;
    juce::Colour well, wellEdge;
    juce::Colour ink, label, caption;
    juce::Colour screenTop, screenBottom, screenBezel, screenGrid, screenText, screenCaption;
    juce::Colour domeHi, domeMid, domeLo, domeRim;
    juce::Colour keyTop, keyBottom, keyEdge;
    juce::Colour ledOff;
    juce::Colour shadow;
    float shadowStrength = 1.0f;
    juce::Colour orange, cobalt, teal, violet, amber, grey;
};

const Theme& theme();
void setTheme (ThemeId);
ThemeId themeId();
bool isDark();
// The user's theme and motion choice (TONAL LAB/AUGUR-5/spatial.xml in the user's application data). With no choice
// saved yet, the skin of AUGUR-5 1.7 and earlier (settings.xml) chooses: LIGHT opens WHITE, NEON NEON, IMPERIAL DARK.
ThemeId loadSavedTheme();
bool loadSavedReducedMotion();
void saveSettings (ThemeId, bool reducedMotion);

// Gentler motion (springs settle at once, the sea slows down): the choice of whoever finds motion hard to follow.
inline bool reducedMotion = false;

// SHOW PARAMETER IDS (SETTINGS): every control carries the ID hosts and presets know it by, for automation and MIDI
// mapping. Off at every start, as on AUGUR-5 1.7.
inline bool showParameterIds = false;

// A section colour by its role (orange, cobalt, teal, violet, amber, grey), so a control follows the theme: WHITE's
// orange is NEON's magenta. A colour that is not one of the theme's accents stays fixed.
struct Accent
{
    int role = -1; // 0 orange, 1 cobalt, 2 teal, 3 violet, 4 amber, 5 grey; -1: fixed
    juce::Colour fixed;
    static Accent of (juce::Colour c); // matched against the current theme's accents
    juce::Colour get() const;          // in the current theme
};

// A section colour as light on a dark screen (brighter in every theme).
juce::Colour emissive (juce::Colour c);
// White or ink: whichever a lit face of this colour carries at 4.5:1 (WCAG AA).
juce::Colour onText (juce::Colour fill);

//==============================================================================
// Type (the plugin's embedded OFL fonts)

struct Fonts
{
    static juce::Font jost (float px, bool medium = false, float trackingEm = 0.0f);
    static juce::Font light (float px, float trackingEm = 0.0f);
    static juce::Font michroma (float px, float trackingEm = 0.0f);
    static juce::Font mono (float px);
};

// Text wider than its area is set smaller to fit (never cut); how much is recorded for the layout check.
void drawText (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> area, const juce::Font& font, juce::Colour colour,
               juce::Justification just);
float textWidth (const juce::Font& font, const juce::String& text);

//==============================================================================
// Layout check: every text box, every control body and every section, in canvas coordinates, while recording.

struct TextRecord
{
    juce::String owner, text;
    juce::Rectangle<float> box;
    float fit = 1.0f;
    juce::Rectangle<float> visible; // what the clip lets through where the text was drawn
};
struct ShapeRecord
{
    juce::String owner;
    juce::Rectangle<float> box;
};
// A section or a well: what sits in it keeps `margin` from its edges.
struct AreaRecord
{
    juce::String name;
    juce::Rectangle<float> box;
    float margin = 0.0f;
};

inline bool recording = false;
inline const juce::Component* layoutRoot = nullptr;
std::vector<TextRecord>& textLog();
std::vector<ShapeRecord>& shapeLog();
std::vector<AreaRecord>& areaLog();
void recordShape (juce::Rectangle<float> localBox);
// A control that holds others (an effect unit and its ON key): what sits in it keeps `margin` from its edges.
void recordArea (juce::Rectangle<float> localBox, const juce::String& name, float margin);

// Sets who owns what is drawn next and where its origin sits in the canvas (restored on destruction).
class LayoutScope
{
public:
    LayoutScope (const juce::Component* c, const juce::String& owner);
    ~LayoutScope();

private:
    juce::Point<float> savedOffset;
    juce::String savedOwner;
};

// Draws `root` with recording on and checks it: OVERLAP, SQUEEZED, CLIPPED, TIGHT (text under 4 px from anything,
// controls under 3 px from each other) and EDGE (inside a section's or a well's margin). Returns the issue count.
int checkLayout (juce::Component& root, juce::String& report);

//==============================================================================
// Light, material and depth

// A soft round glow (a cached sprite per colour, drawn at the given opacity, scaled by the theme's bloom).
void drawGlow (juce::Graphics& g, juce::Point<float> centre, float radius, juce::Colour colour, float alpha);
// A soft drop shadow under a rounded rectangle (layered, it reads as blurred).
void drawSoftShadow (juce::Graphics& g, juce::Rectangle<float> r, float corner, float alpha, float offsetY, float spread);

// A raised section: soft elevation, lit top rim (NEON: a lit tube all round), LED and title, a light strip.
void drawSlab (juce::Graphics& g, juce::Rectangle<float> r, const juce::String& title, juce::Colour accent, float stripRight = -1.0f);
// The instrument's case (KnobArt.h): the back rail under the header, higher than the panel, and the strip's deck,
// lower, each with its lit edge and front face. Drawn on the desk, before the sections.
void drawCaseStep (juce::Graphics& g);
// The shadows the back rail and the panel's edge cast toward the player. After the strip's plate.
void drawCaseShadow (juce::Graphics& g);
// The modelled cheeks at both ends, higher than everything, in the canvas's side margins. Drawn last.
void drawCaseCheeks (juce::Graphics& g);
// A recessed area inside a section, with an optional small title (a control's groove has none).
void drawWell (juce::Graphics& g, juce::Rectangle<float> r, float corner, const juce::String& title = {}, juce::Colour accent = {});
// Dark glass screen: bezel and body (draw the content after it, then the glass).
void drawScreen (juce::Graphics& g, juce::Rectangle<float> r, float corner);
void drawScreenGlass (juce::Graphics& g, juce::Rectangle<float> r, float corner);
void drawCaption (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r, juce::Justification just = juce::Justification::centredLeft);
void drawNote (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r);
// A name under a control, set like the knobs' names (for keys that sit on a knob row).
void drawControlName (juce::Graphics& g, const juce::String& text, juce::Rectangle<float> r);

float drawAugurLogo (juce::Graphics& g, float x, float y);
void drawBrand (juce::Graphics& g, juce::Rectangle<float> area, bool stacked, juce::RectanglePlacement placement);

// Pictures every open SPATIAL canvas shares (the glow sprites, native images). Each canvas holds a
// juce::SharedResourcePointer<SharedImages>, so they are released with the last canvas, never after the graphics
// system is gone (a static cache outlived Direct2D when a host unloaded the plugin, and its process hung on exit).
struct SharedImages
{
    std::map<juce::uint32, juce::Image> glows;
};

// An image cached at the screen's pixel density, redrawn when the size, the density or the theme changes.
struct PixelCache
{
    juce::Image image;
    float scale = 0.0f;
    int themeKey = -1;
    int w = 0, h = 0;
    // Draws the cached picture of `paint` (in a w x h area at `at`), rebuilding it first when needed.
    void draw (juce::Graphics& g, juce::Point<float> at, int width, int height, const std::function<void (juce::Graphics&)>& paint);
    void invalidate() { image = {}; } // drawn again on the next draw (what it shows changed)
};

// A picture's area averaged down (premultiplied, no shimmer) or resampled up to width x height: a software image.
juce::Image areaScaled (const juce::Image& source, juce::Rectangle<int> area, int width, int height);

// The modelled keys, section plates, screws and fader caps (KnobArt.h, pictures by augur_knob_lab parts), fitted to
// each size drawn in the current theme. Message thread; each user holds a juce::SharedResourcePointer to it, so the
// pictures go with the last canvas.
class ModelArt
{
public:
    // A key in its cut-out, `width` x `height` interface pixels (its outline inset by keyMargin), up or pressed down.
    juce::Image key (bool down, int width, int height, float scale);
    // A plate, `width` x `height` pixels at the display's density (its top face, plateMargin round it and the room for
    // its front face): a software picture, made for each call (the canvas keeps what it draws).
    juce::Image plate (int width, int height, float scale);
    // A screw head, screwPicture interface pixels across; `turn` picks one of its turns.
    juce::Image screw (int turn, float scale);
    // A fader's cap, faderPicture interface pixels across, centred on its footprint.
    juce::Image fader (float scale);
    // A cheek of the case, cheekPicture interface pixels across and the canvas's height (its shadow in the picture).
    juce::Image cheek (bool right, float scale);

private:
    const juce::Image& source (const char* kind); // decoded, in the current theme
    std::map<juce::String, juce::Image> decoded, fitted;
};

//==============================================================================
// Motion (emilkowalski/skills, "animate" and "apple-design"): springs for anything the hand can interrupt (they
// retarget from the current value), 100-300 ms for UI feedback.

struct Spring
{
    float value = 0.0f, velocity = 0.0f, target = 0.0f;
    // response: seconds to settle (Apple's "response"); damping 1 = no overshoot.
    void step (float dt, float response, float damping = 1.0f);
    bool moving() const noexcept;
    void snap (float v) noexcept
    {
        value = target = v;
        velocity = 0.0f;
    }
};

} // namespace augur5::spatial
