#pragma once

#include "Pages.h"

#include "../PluginProcessor.h"

namespace augur5::spatial
{

// The 1536 x 1024 design canvas of AUGUR-5's interface: header, tabs, the open page, the performance strip and the
// footer. Every control is bound to its parameter; one frame tick reads the instrument and steps every animation.
class Canvas final : public juce::Component
{
public:
    static constexpr int width = 1536, height = 1024, numTabs = 6;

    explicit Canvas (Augur5Processor& processor);
    ~Canvas() override;

    void paint (juce::Graphics&) override;
    void paintOverChildren (juce::Graphics&) override;
    void showTab (int index);
    int getTab() const noexcept { return tab; }
    // One frame: what the instrument does into `live`, then every animation (the editor's timer; tools call it too).
    void tick (float dt);
    // After a theme change: the cached pictures are drawn again.
    void themeChanged();

    std::function<void (ThemeId)> onTheme;
    std::function<void (bool)> onReducedMotion;

    // The PRESETS and SETTINGS panels (the editor gives them its dialogs; tools build them without).
    void buildPanels (PresetPanel::Actions presetActions, SettingsPanel::Actions settingsActions);
    void openPresets (const juce::String& category = {}); // all collections, or the FACTORY family named
    void openSettings();
    void closePanels();
    Panel* openPanel() const; // the panel on screen, if any
    void showEffect (int id);  // the FX page's editor for that effect (0..7 the rack units, 8 FUZZ)

private:
    void paintBackground (juce::Graphics&);
    void paintParameterIds (juce::Graphics&); // SHOW PARAMETER IDS: each visible control's ID on a small tag
    void buildHeader();
    void buildMain();
    void buildMod();
    void buildArp();
    void buildVoice();
    void buildFx();
    void buildAugury();
    void selectFx (int id);
    void buildStrip();
    void buildFooter();

    LedKnob* knob (juce::Component& page, const juce::String& id, const juce::String& name, int d, int cx, int cy, juce::Colour c, bool bipolar = false,
                   float labelW = 0.0f);
    Key* key (juce::Component& page, const juce::String& id, const juce::String& text, int x, int y, int w, juce::Colour c, int h = 28);
    Key* waveKey (juce::Component& page, const juce::String& id, Key::Icon icon, int x, int y, juce::Colour c, int w = 34, int h = 24);
    KeyGroup* group (juce::Component& page, const juce::String& id, juce::StringArray items, int x, int y, int itemW, int gap, juce::Colour c, int h = 28);
    Choice* choice (juce::Component& page, const juce::String& id, int x, int y, int w, juce::Colour c);
    template <typename T>
    T* add (juce::Component& parent, std::unique_ptr<T> c, juce::Rectangle<int> bounds)
    {
        auto* raw = c.get();
        parent.addAndMakeVisible (*raw);
        raw->setBounds (bounds);
        if (auto* a = dynamic_cast<Animated*> (raw))
            animated.push_back (a);
        owned.push_back (std::move (c));
        return raw;
    }

    juce::SharedResourcePointer<SharedImages> sharedImages; // first: released after every control that draws with it
    juce::SharedResourcePointer<ModelArt> modelArt; // the modelled keys, plates and caps, kept while the canvas is open
    Augur5Processor& proc;
    APVTS& state;
    LiveState live;
    std::array<std::unique_ptr<juce::Component>, numTabs> pages;
    std::vector<std::unique_ptr<juce::Component>> owned;
    std::vector<Animated*> animated;
    PixelCache background;
    int tab = 0, lastHeld = 0;
    ParamLink lfoWave, lfoSync, lfo2Wave, lfo2Sync, voiceCount;
    TabBar* tabs = nullptr;
    PianoKeys* keyboard = nullptr;
    KeyGroup* themeGroup = nullptr;
    Key* motionKey = nullptr;
    FxLive fxLive;
    FxRack* fxRack = nullptr;
    FxScreen* fxScreen = nullptr;
    std::array<juce::Component*, fx::count> fxEditors {};
    OmenAmount* omenAmount = nullptr;
    std::array<Key*, AuguryModel::numGroups> omenLocks {};

    // Frame meter (only with AUGUR_SPATIAL_FRAMES=<file>): every paint of the canvas, its children included, timed on
    // the message thread with the host's own renderer; the mean and the worst of every 150 frames go to the file.
    juce::File frameLog;
    float flyClock = -1.0f; // measurement only (AUGUR_SPATIAL_FLY): the bird circling the AUGURY field
    juce::int64 frameStart = 0;
    double frameSum = 0.0, frameWorst = 0.0;
    int frameCount = 0;

    // Last: removed from the canvas before anything else goes.
    std::unique_ptr<PresetPanel> presetPanel;
    std::unique_ptr<SettingsPanel> settingsPanel;
};

// The editor: the canvas scaled to the window (fixed 3:2), the frame timer, undo steps per gesture.
class SpatialEditor final : public juce::AudioProcessorEditor, private juce::Timer
{
public:
    explicit SpatialEditor (Augur5Processor&);
    ~SpatialEditor() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;

    Canvas& getCanvas() noexcept { return canvas; }
    void setScale (float scale);
    float fitScale() const;
    // A theme for this process only (the tools' snapshots and checks): open editors follow, the user's choice stays.
    static void previewTheme (ThemeId id);

private:
    void timerCallback() override;
    void showSaveDialog();
    void showInstallPackDialog();
    void showAddFolderDialog();
    static void applyTheme (ThemeId id);

    Augur5Processor& processor;
    juce::LookAndFeel_V4 look; // menus, tooltips and dialogs in the theme's colours (one per editor: nothing static)
    Canvas canvas;
    juce::TooltipWindow tooltips { this, 600 };
    std::unique_ptr<juce::AlertWindow> saveDialog;
    std::unique_ptr<juce::FileChooser> packChooser;
    juce::uint32 lastTick = 0;
};

} // namespace augur5::spatial
