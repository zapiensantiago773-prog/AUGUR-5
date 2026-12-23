#pragma once

#include "Look.h"

#include <juce_audio_processors/juce_audio_processors.h>

#include <array>

namespace augur5::spatial
{

using APVTS = juce::AudioProcessorValueTreeState;

// Everything that moves: the editor's one timer steps it (the editor collects them from its component tree).
class Animated
{
public:
    virtual ~Animated() = default;
    virtual void animate (float dt) = 0;
};

//==============================================================================
// A control's parameter. Read on the frame tick (no listener: automation moving a parameter on every audio block
// never repaints a control outside the frame, D-063); written by the hand inside host gestures, so hosts record
// automation and APVTS records undo.
// Tools only (never set in the plugin): picks an item of a popup menu at once (returns its id, 0 = dismissed), so a
// check can use a choice's list as a user does. Every control bound to a parameter carries its ID as componentID.
inline std::function<int (const juce::PopupMenu&)> menuPickForTools;

class ParamLink
{
public:
    ParamLink() = default;
    ParamLink (APVTS& state, const juce::String& id);

    bool isValid() const noexcept { return param != nullptr; }
    juce::RangedAudioParameter* get() const noexcept { return param; }

    float normalised() const noexcept { return param != nullptr ? param->getValue() : 0.0f; }
    float defaultNormalised() const noexcept { return param != nullptr ? param->getDefaultValue() : 0.0f; }
    float value() const noexcept { return param != nullptr ? param->convertFrom0to1 (param->getValue()) : 0.0f; } // in the parameter's own units
    juce::String text() const;                    // the value as the host shows it ("1.20 kHz", "45 %")
    juce::String name() const;                    // the parameter's name ("Filter Cutoff")
    juce::StringArray choices() const;            // a choice parameter's items (an int's values)
    int index() const noexcept;                   // a choice, int or bool parameter's step (0-based)
    int numSteps() const noexcept;

    void begin();
    void set (float normalised);
    void end();
    void setOnce (float normalised); // one complete gesture (keys, groups, a double-click)
    void setIndex (int step);        // one complete gesture to a step of a choice, int or bool

private:
    juce::RangedAudioParameter* param = nullptr;
    bool inGesture = false;
};

//==============================================================================
// The exact value, typed: a right-click on a knob, a fader or a matrix amount opens this field over its name, the value
// selected in the parameter's own text ("1.20 kHz"). Return sets what was typed, read in the units the parameter shows
// ("1.2k", "800", "45" for 45 %, "500 ms" or "0.5 s"), in one gesture; Escape or a click elsewhere leaves the value as it was.
class ValueEntry final : public juce::TextEditor
{
public:
    ValueEntry (const ParamLink& link, juce::Colour accent);
    std::function<void()> onClose; // called once, after the field is done (the owner then removes it)
    // Sets the parameter from typed text; false (nothing changes) if the text holds no number or choice.
    static bool apply (ParamLink& link, const juce::String& text);

private:
    void finish (bool set);
    ParamLink link;
    bool done = false;
};

//==============================================================================
namespace knobart
{
enum class Style;
}

// The knobs' bodies as pictures at each size drawn (KnobArt.h, augur_knob_lab assets); shared by every knob, message
// thread.
class KnobBodies
{
public:
    ~KnobBodies();
    // The pictures of a style's body across one repeat of its grip, `pixels` across the knob; nullptr if missing.
    const std::vector<juce::Image>* frames (knobart::Style, ThemeId, float pixels);

private:
    std::array<juce::Image, 3 * numThemes> rows; // decoded, by style and theme
    std::map<int, std::vector<juce::Image>> sized;
};
// As on an instrument: the large knobs with a skirt, the middle sizes knurled, the small ones turrets.
knobart::Style styleFor (int diameter);

// A modelled knob (KnobArt.h: a turret, a knurled knob or a skirted one, by size) with a scale printed round it and a
// fine line on its top in the section colour; no lights on it (the class keeps its name from the LED ring it had).
// Drag up and down (Shift: fine), wheel, double-click: default. The name shows the exact value while the hand is on it.
class LedKnob final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    LedKnob (APVTS& state, const juce::String& paramId, const juce::String& name, int diameter, juce::Colour accent, bool bipolar = false,
             float labelWidth = 0.0f);

    void place (int cx, int cy); // centre of the knob, in the parent
    float getValue() const noexcept { return shown.target; }
    void openValueEntry(); // the typed value field (a right-click)
    // Dimmed while another control decides (a synced LFO plays its NOTE, its RATE waits).
    std::function<bool()> dimmed;

    void paint (juce::Graphics&) override;
    bool hitTest (int x, int y) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void animate (float dt) override;

private:
    juce::Point<float> centre() const;
    juce::Rectangle<float> labelArea() const;
    void paintKnob (juce::Graphics& g);

    ParamLink link;
    juce::String name;
    int d;
    Accent role; // the section colour by role: it follows the theme
    bool bipolar;
    float labelW;
    Spring shown, hover, touch;
    float dragStart = 0.0f, dim = 0.0f;
    bool dragging = false;
    juce::SharedResourcePointer<KnobBodies> bodies;
    std::unique_ptr<ValueEntry> entry;
    // The whole knob at rest, drawn again when its value moves.
    PixelCache still;
    float stillValue = -1.0f;
};

//==============================================================================
// A key that lights up from inside: raised ceramic (or graphite) when off; when on, its face glows in the section
// colour (never past its own shape). Presses answer on mouse-down; light fades in 140 ms.
class Key final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    enum class Icon
    {
        none,
        saw,
        pulse,
        triangle,
        square,
        sampleHold,
        sine,
        sawDown,
        smooth // smoothed random
    };

    Key (const juce::String& text, juce::Colour accent, Icon icon = Icon::none, bool showLed = true);

    // A key for a bool parameter, or for one step of a choice (on = that step; off = step 0).
    void bind (APVTS& state, const juce::String& paramId, int onStep = 1);
    // Any other state: polled every frame (e.g. the LFO's combined waves).
    std::function<bool()> follow;
    std::function<void (bool)> onChange; // the hand's click (after the state flipped, for toggles)
    std::function<void()> onClick;       // a momentary action key
    bool toggles = true;
    float fontPx = 9.5f;
    // Where the state light sits: beside the text, or as a bar above it on keys too narrow for both.
    enum class LedPlace
    {
        automatic,
        beside,
        top,
        none
    };
    LedPlace ledPlace = LedPlace::automatic;

    bool isOn() const noexcept { return on; }
    void setOn (bool shouldBeOn);
    const juce::String& getText() const noexcept { return text; }

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    juce::String text;
    Accent role; // the section colour by role: it follows the theme
    Icon icon;
    bool showLed;
    bool on = false;
    ParamLink link;
    int onStep = 1;
    Spring light, press, hover;
    void paintKey (juce::Graphics& g);
    // The key at rest, drawn again when its light changes (a key repainted under a moving neighbour is one picture).
    PixelCache still;
    float stillLight = -1.0f;
};

// Draws a modelled key (KnobArt.h) in its cut-out, `r` its outline: up, or down while pressed or lit; lit, its top
// glows in the section colour from inside (nothing spills off it). Returns its top face, where the legend goes.
// Shared by keys, groups, the tab bar and the FX units.
juce::Rectangle<float> drawKeyFace (juce::Graphics& g, juce::Rectangle<float> r, juce::Colour accent, float light, float press, float hover);

//==============================================================================
// One of several, a row of keys in a recessed track: the chosen one down and lit, the light handed on as the choice
// slides. Bound to a choice parameter.
class KeyGroup final : public juce::Component, public Animated
{
public:
    KeyGroup (juce::StringArray items, juce::Colour accent, int itemWidth, int gap);
    void bind (APVTS& state, const juce::String& paramId);
    int getSelected() const noexcept { return selected; }
    void setSelected (int index);
    const juce::StringArray& getItems() const noexcept { return items; }
    juce::Point<float> itemCentre (int i) const { return itemBounds (i).getCentre(); }
    std::function<void (int)> onChange;
    float fontPx = 9.5f;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    juce::Rectangle<float> itemBounds (int i) const;
    juce::StringArray items;
    Accent role; // the section colour by role: it follows the theme
    ParamLink link;
    int selected = 0, itemW, gap, hot = -1;
    Spring slide;
};

//==============================================================================
// A small dark screen that shows a choice parameter; click for the list.
class Choice final : public juce::Component, public Animated
{
public:
    Choice (APVTS& state, const juce::String& paramId, juce::Colour accent);
    juce::String prefix; // a small name inside the screen before the value ("OCT"), so no caption is needed above
    std::function<bool()> dimmed;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { repaint(); }
    void mouseExit (const juce::MouseEvent&) override { repaint(); }
    void animate (float dt) override;

private:
    ParamLink link;
    juce::StringArray items;
    Accent role; // the section colour by role: it follows the theme
    int shownIndex = -1;
    float dim = 0.0f;
};

//==============================================================================
// A bipolar amount (a matrix slot's): a groove whose light grows from the centre to the value, warm above zero and
// cold below, with the exact value beside it. Drag sideways (Shift: fine), wheel, double-click: zero.
class AmountBar final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    AmountBar (APVTS& state, const juce::String& paramId);
    // False while the amount cannot act (the route is struck through and the tooltip says why).
    std::function<bool()> active;
    juce::String inactiveReason;

    void paint (juce::Graphics&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void animate (float dt) override;

    static constexpr float readoutWidth = 54.0f;
    void openValueEntry(); // the typed value field over the readout (a right-click)

private:
    juce::Rectangle<float> groove() const;
    std::unique_ptr<ValueEntry> entry;
    ParamLink link;
    juce::String baseTip;
    Spring shown, hover;
    float dragStart = 0.0f;
    bool dragging = false, isActive = true;
};

//==============================================================================
// LEVEL: a fader in a slot cut into the panel, a printed scale beside it, a modelled cap.
class Fader3D final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    Fader3D (APVTS& state, const juce::String& paramId, const juce::String& label, juce::Colour accent);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void animate (float dt) override;
    void openValueEntry(); // the typed value field over the name (a right-click)

private:
    juce::Rectangle<float> track() const;
    juce::Rectangle<float> labelArea() const;
    void setFromY (float y);
    std::unique_ptr<ValueEntry> entry;
    ParamLink link;
    juce::String label;
    Accent role; // the section colour by role: it follows the theme
    float shownValue = 0.0f;
    Spring hover;
    bool dragging = false;
};

// PITCH / MOD: a ribbed cylinder in a slot, its marker band lit. It shows what the instrument receives; dragging it
// plays the wheel (PITCH springs back to the centre on release).
class Wheel3D final : public juce::Component, public Animated
{
public:
    Wheel3D (bool pitch, juce::Colour accent, std::function<float()> received, std::function<void (float)> send);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    bool pitch;
    Accent role; // the section colour by role: it follows the theme
    std::function<float()> received;
    std::function<void (float)> send;
    bool held = false;
    float grabValue = 0.0f;
    Spring shown;
};

// An LED with its caption (BEND, MOD, AT, GATE).
class Led final : public juce::Component, public Animated
{
public:
    Led (const juce::String& caption, juce::Colour accent, std::function<float()> level);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    juce::String caption;
    Accent role; // the section colour by role: it follows the theme
    std::function<float()> level;
    float shownLevel = 0.0f;
};

// VOICES: the voice count on a small screen, with - and + either side.
class VoiceCounter final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    VoiceCounter (APVTS& state, const juce::String& paramId);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    ParamLink link;
    int shown = -1;
};

// The tabs: one track, the open tab a lit key that slides.
class TabBar final : public juce::Component, public Animated
{
public:
    explicit TabBar (juce::StringArray names);
    std::function<void (int)> onChange;
    void setSelected (int index);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    juce::Rectangle<float> tabBounds (int i) const;
    juce::StringArray names;
    int selected = 0, hot = -1;
    Spring slide;
};

// A header icon (undo, redo, settings): drawn paths, a soft lit disc on hover.
class IconButton final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    IconButton (std::vector<juce::Path> paths, const juce::String& tooltip);
    std::function<void()> onClick;
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void animate (float dt) override;

private:
    std::vector<juce::Path> paths;
    juce::String tip;
    Spring hover;
};

} // namespace augur5::spatial
