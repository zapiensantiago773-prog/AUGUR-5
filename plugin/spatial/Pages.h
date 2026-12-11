#pragma once

#include "Screens.h"

#include "../AuguryModel.h"

#include <deque>

// The FX and AUGURY pages of AUGUR-5's interface, and its two panels (presets, settings).
namespace augur5::spatial
{

//==============================================================================
// FX

// What the FX page reads from the processor (live values of the effects, the rack order).
struct FxLive
{
    std::function<std::array<int, 8>()> getOrder;
    std::function<void (const std::array<int, 8>&)> setOrder;
    std::function<float()> compGainReduction, phaserHz, flangerMs, echoHeadMs; // dB, Hz, ms, ms
    std::function<double()> tempo;
};

// Effect ids: 0..7 the rack units (the engine's order of FxId), 8 FUZZ (on the voice bus, before the rack, fixed).
namespace fx
{
inline constexpr int fuzz = 8, count = 9;
const char* title (int id);
const char* onParam (int id);
juce::Colour accent (int id); // in the current theme

// One effect's controls, in the order they are laid out.
struct Item
{
    const char* id;
    const char* label;
};
struct ChoiceItem
{
    const char* id;
    const char* label;
    juce::StringArray (*labels)();
};
struct Spec
{
    const char* about;
    std::vector<ChoiceItem> choices; // rows of keys
    std::vector<Item> knobs;
    std::vector<Item> keys;     // switches
    std::vector<Item> screens;  // small choice screens (a NOTE when synced, a pitch)
    std::vector<const char*> bipolar; // knobs lit from the centre
};
const Spec& spec (int id);
} // namespace fx

class FxRack;

// One unit of the chain: its place, its name and an ON key (a child); click to edit it, drag it along the chain to
// move it (FUZZ stays first: it sits on the voice bus).
class FxSlot final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    FxSlot (FxRack& rack, APVTS& state, int id);
    int getId() const noexcept { return id; }
    void setPlace (int position);
    void setSelected (bool shouldBeSelected);

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover.target = 1.0f; }
    void mouseExit (const juce::MouseEvent&) override { hover.target = 0.0f; }
    void animate (float dt) override;

private:
    FxRack& rack;
    int id;
    ParamLink on;
    int position = 0;
    bool selected = false, active = false;
    Spring light, hover, lift;
};

// The chain: FUZZ, then the eight rack units in the processor's order. The order is read every frame (a preset or
// a session may change it); a drag reorders the units live and hands the order over on release.
class FxRack final : public juce::Component, public Animated
{
public:
    static constexpr int slotW = 142, slotH = 88, gap = 15;
    FxRack (APVTS& state, FxLive& live);

    FxSlot& slot (int id) { return *slots[static_cast<size_t> (id)]; }
    int getSelected() const noexcept { return selected; }
    void select (int id);
    std::function<void (int)> onSelect;

    void drag (int id, int x); // rack coordinates
    void drop();
    void animate (float dt) override;

private:
    void layout();
    FxLive& live;
    std::vector<std::unique_ptr<FxSlot>> slots;
    std::array<int, 8> order { 0, 1, 2, 3, 4, 5, 6, 7 };
    int selected = fx::fuzz, dragging = -1;
};

// What the selected effect does, drawn from its settings and its live values: a drive's transfer curve, the chorus's
// delay lines, the phaser's and flanger's response at the current sweep, the delay's repeats, the tape loop and its
// heads, the reverb's decay, the compressor's gain reduction, the fuzz's clipping and tone stack.
class FxScreen final : public juce::Component, public Animated
{
public:
    FxScreen (APVTS& state, FxLive& live);
    void setEffect (int id);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    float raw (const char* paramId) const;
    std::vector<float> inputs() const; // what the picture depends on: it repaints when one changes
    float trackedValue() const;        // what the phaser, flanger and compressor scenes keep a history of
    void header (juce::Graphics&, juce::Rectangle<float> r, const juce::String& left, const juce::String& right) const;

    APVTS& state;
    FxLive& live;
    int id = fx::fuzz;
    std::vector<float> shownInputs;
    double clock = 0.0;
    float gainReduction = 0.0f;
    // The recent past of the sweep, the delay or the gain reduction, newest first (one per frame while it runs).
    static constexpr int historySize = 44;
    std::array<float, historySize> history {};
    int historyFilled = 0;
    PixelCache body; // the screen and its floor
};

//==============================================================================
// AUGURY

// The morph field: the augur's patch of ground in depth under a night sky, the four captured sounds at its corners
// (beacons as tall as their share of the blend, threads of light to the bird) and a bird to drag between them.
class MorphField final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    explicit MorphField (AuguryModel& model);
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void animate (float dt) override;
    // Where a point of the field (MORPH X / Y, 0..1) is on screen, in this component (the checks aim the mouse there).
    juce::Point<float> pointFor (juce::Point<float> normalised) const;

private:
    juce::Rectangle<float> field() const;
    float scaleAt (float v) const; // how much the ground shrinks at that depth (1 at the near edge)
    juce::Point<float> project (juce::Point<float> normalised, float height = 0.0f) const;
    juce::Point<float> unproject (juce::Point<float> p) const; // the point of the ground under p
    juce::Point<float> corner (int c) const;
    juce::Point<float> toField (juce::Point<float> normalised) const;
    void moveTo (juce::Point<float> p);

    AuguryModel& model;
    std::deque<juce::Point<float>> trail;
    juce::Point<float> shownBird { -1.0f, -1.0f };
    float flap = 0.0f;
    float pulse = 1.0f; // the ring where the bird lands: 0 .. 1 (done)
    int shownRevision = -1;
    PixelCache body; // the screen, the sky, the ground and its grid
};

// A corner's badge, the name of its sound and its place; it also enables RECALL and CLEAR when the corner is filled.
class CornerName final : public juce::Component, public Animated
{
public:
    CornerName (AuguryModel& model, int corner);
    std::vector<juce::Component*> needsSound; // keys that act only on a filled corner
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    AuguryModel& model;
    int index;
    int shownRevision = -1;
};

// OMEN's AMOUNT (not a parameter: how far one cast moves the sound): a groove lit from the left, the value beside it.
class OmenAmount final : public juce::Component, public Animated, public juce::SettableTooltipClient
{
public:
    static constexpr float defaultValue = 0.35f, readoutWidth = 54.0f;
    OmenAmount();
    float getValue() const noexcept { return value; }
    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseDoubleClick (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    void mouseEnter (const juce::MouseEvent&) override { hover.target = 1.0f; }
    void mouseExit (const juce::MouseEvent&) override { hover.target = 0.0f; }
    void animate (float dt) override;

private:
    juce::Rectangle<float> groove() const;
    void setValue (float v);
    float value = defaultValue, dragStart = 0.0f;
    Spring shown, hover;
};

// The number of the last omen cast (the seed that reproduces it).
class OmenNumber final : public juce::Component, public Animated
{
public:
    explicit OmenNumber (AuguryModel& model);
    void paint (juce::Graphics&) override;
    void animate (float dt) override;

private:
    AuguryModel& model;
    juce::uint32 shown = 0;
    Spring flash;
};

//==============================================================================
// Panels: full-canvas cards over a still, veiled picture of the instrument. While one is open the canvas below is not
// painted (the panel is opaque) and its animations pause; a click outside the card or Esc closes it.
class Panel : public juce::Component
{
public:
    Panel();
    void open (juce::Component& canvas);
    void close();
    void refreshBackdrop(); // after a theme or size change while open
    void animate (float dt);
    std::function<void()> onClosed;

    void paint (juce::Graphics&) override;
    void mouseDown (const juce::MouseEvent&) override;
    bool keyPressed (const juce::KeyPress&) override;

protected:
    template <typename T>
    T* add (std::unique_ptr<T> c, juce::Rectangle<int> bounds, juce::Component* parent = nullptr)
    {
        auto* raw = c.get();
        (parent != nullptr ? *parent : static_cast<juce::Component&> (*this)).addAndMakeVisible (*raw);
        raw->setBounds (bounds);
        if (auto* a = dynamic_cast<Animated*> (raw))
            animated.push_back (a);
        owned.push_back (std::move (c));
        return raw;
    }
    virtual void opened() {}
    virtual void paintContent (juce::Graphics&) = 0;
    juce::Rectangle<int> card;
    juce::String title;
    float stripRight = -1.0f; // where the title's light strip ends (-1: the card's edge)

private:
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Animated*> animated;
    juce::Component* canvas = nullptr;
    juce::Image backdrop;
};

// PRESETS: collections (FACTORY, each installed pack, USER) and their categories on the left, a searchable list on
// the right. Click: audition; double-click or Enter: load and close; Up / Down: step and audition; Esc: close.
class PresetPanel final : public Panel
{
public:
    struct Actions
    {
        std::function<void()> save, install, addFolder, openFolder;
    };
    PresetPanel (augur5::PresetManager& presets, Actions actions);
    ~PresetPanel() override;
    void openOn (juce::Component& canvas, const juce::String& category);
    void resized() override;

private:
    struct Entry
    {
        juce::String name, collection, category;
        int factory = -1; // factory index, or -1 for a file
        juce::File file;
    };
    struct ListModel;
    void opened() override;
    void paintContent (juce::Graphics&) override;
    void rescan();
    void refreshCategories();
    void refreshPresets();
    void load (int row, bool andClose);

    augur5::PresetManager& presets;
    Actions actions;
    std::vector<Entry> entries;
    std::vector<int> visible;
    juce::StringArray collections, categories;
    int collection = 0, category = 0;
    juce::String pendingCategory;
    std::unique_ptr<ListModel> collectionModel, categoryModel, presetModel;
    juce::ListBox collectionList, categoryList, presetList;
    juce::TextEditor search;
};

// SETTINGS: window size, theme and motion, sound quality, the oscillator circuit, presets, version.
class SettingsPanel final : public Panel
{
public:
    struct Actions
    {
        std::function<float()> currentScale;
        std::function<void (float)> setScale; // a chosen size (remembered with the session)
        std::function<void()> fitScale;       // the largest size the screen holds
        std::function<void (ThemeId)> setTheme;
        std::function<void (bool)> setReducedMotion;
        std::function<void (bool)> setShowIds; // SHOW PARAMETER IDS on every open window
        std::function<void()> save, install, addFolder, openFolder;
    };
    SettingsPanel (APVTS& state, Actions actions);

private:
    void paintContent (juce::Graphics&) override;
    Actions actions;
};

} // namespace augur5::spatial
