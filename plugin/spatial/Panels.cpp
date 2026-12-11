#include "Pages.h"

#include "../Parameters.h"

// The panels: PRESETS and SETTINGS.
namespace augur5::spatial
{

namespace
{
namespace P = augur5::params;
juce::String u8 (const char* s) { return juce::String::fromUTF8 (s); }
} // namespace

//==============================================================================
// Panel

Panel::Panel()
{
    setOpaque (true);
    setWantsKeyboardFocus (true);
}

void Panel::open (juce::Component& c)
{
    canvas = &c;
    setVisible (false);
    refreshBackdrop();
    setVisible (true);
    toFront (true);
    opened();
    if (isShowing())
        grabKeyboardFocus();
}

void Panel::close()
{
    setVisible (false);
    backdrop = {};
    if (onClosed)
        onClosed();
}

void Panel::refreshBackdrop()
{
    if (canvas == nullptr)
        return;
    // A still picture of the instrument at the screen's pixel density, taken with the panel hidden.
    const bool wasVisible = isVisible();
    if (wasVisible)
        setVisible (false);
    float scale = juce::Component::getApproximateScaleFactorForComponent (canvas);
    if (auto* peer = canvas->getPeer())
        scale *= static_cast<float> (peer->getPlatformScaleFactor());
    backdrop = canvas->createComponentSnapshot (canvas->getLocalBounds(), true, juce::jlimit (0.25f, 4.0f, scale));
    if (wasVisible)
        setVisible (true);
}

void Panel::animate (float dt)
{
    for (auto* a : animated)
        a->animate (dt);
}

void Panel::paint (juce::Graphics& g)
{
    const auto& t = theme();
    if (backdrop.isValid())
        g.drawImage (backdrop, getLocalBounds().toFloat());
    else
        g.fillAll (t.deskBottom);
    g.fillAll ((t.dark ? juce::Colours::black : t.deskBottom).withAlpha (t.dark ? 0.66f : 0.7f));
    drawSlab (g, card.toFloat(), title, t.orange, stripRight);
    paintContent (g);
}

void Panel::mouseDown (const juce::MouseEvent& e)
{
    if (! card.contains (e.getPosition()))
        close(); // a click on the veil
}

bool Panel::keyPressed (const juce::KeyPress& key)
{
    if (key == juce::KeyPress::escapeKey)
    {
        close();
        return true;
    }
    return false;
}

//==============================================================================
// PresetPanel

struct PresetPanel::ListModel final : juce::ListBoxModel
{
    std::function<int()> count;
    std::function<void (juce::Graphics&, int, int, int, bool)> paint;
    std::function<void (int)> selected, chosen;
    bool silent = false;

    int getNumRows() override { return count ? count() : 0; }
    void paintListBoxItem (int row, juce::Graphics& g, int w, int h, bool sel) override
    {
        if (paint)
            paint (g, row, w, h, sel);
    }
    void selectedRowsChanged (int row) override
    {
        if (! silent && row >= 0 && selected)
            selected (row);
    }
    void listBoxItemDoubleClicked (int row, const juce::MouseEvent&) override
    {
        if (chosen)
            chosen (row);
    }
    void returnKeyPressed (int row) override
    {
        if (chosen)
            chosen (row);
    }
};

namespace
{
void styleList (juce::ListBox& list)
{
    const auto& t = theme();
    list.setRowHeight (32);
    list.setColour (juce::ListBox::backgroundColourId, t.well);
    list.setColour (juce::ListBox::outlineColourId, t.wellEdge.darker (t.dark ? 0.0f : 0.08f));
    list.setOutlineThickness (1);
    auto& bar = list.getVerticalScrollBar();
    bar.setColour (juce::ScrollBar::thumbColourId, t.orange.withAlpha (0.5f));
    bar.setColour (juce::ScrollBar::trackColourId, juce::Colours::transparentBlack);
}

// A row: the selected one lit from its left edge; the sound that plays in the accent; a tag on the right.
void paintRow (juce::Graphics& g, int w, int h, bool selected, bool current, const juce::String& text, const juce::String& tag)
{
    const auto& t = theme();
    if (selected)
    {
        g.setColour (t.orange.withAlpha (t.dark ? 0.16f : 0.1f));
        g.fillRect (0, 0, w, h);
        g.setColour (t.orange);
        g.fillRoundedRectangle (3.0f, 5.0f, 3.0f, static_cast<float> (h) - 10.0f, 1.5f);
    }
    else
    {
        g.setColour (t.slabEdge.withAlpha (0.6f));
        g.fillRect (16, h - 1, w - 32, 1);
    }
    const auto ink = current ? (t.dark ? emissive (t.orange) : t.orange.darker (0.3f)) : (selected ? t.ink : t.label);
    g.setColour (ink);
    g.setFont (Fonts::jost (13.0f, current || selected, 0.02f));
    g.drawFittedText (text, 18, 0, w - (tag.isEmpty() ? 30 : 230), h, juce::Justification::centredLeft, 1, 0.9f);
    if (tag.isNotEmpty())
    {
        g.setColour (t.caption);
        g.setFont (Fonts::jost (9.5f, true, 0.14f));
        g.drawFittedText (tag, w - 214, 0, 196, h, juce::Justification::centredRight, 1, 0.9f);
    }
}
} // namespace

PresetPanel::PresetPanel (augur5::PresetManager& pm, Actions a) : presets (pm), actions (std::move (a))
{
    title = "PRESETS";
    card = { 136, 96, 1264, 832 };
    stripRight = static_cast<float> (card.getRight() - 24 - 440 - 20); // short of the search field

    collectionModel = std::make_unique<ListModel>();
    collectionModel->count = [this] { return collections.size(); };
    collectionModel->paint = [this] (juce::Graphics& g, int row, int w, int h, bool sel) { paintRow (g, w, h, sel, false, collections[row], {}); };
    collectionModel->selected = [this] (int row) {
        collection = row;
        category = 0;
        refreshCategories();
        refreshPresets();
    };

    categoryModel = std::make_unique<ListModel>();
    categoryModel->count = [this] { return categories.size(); };
    categoryModel->paint = [this] (juce::Graphics& g, int row, int w, int h, bool sel) { paintRow (g, w, h, sel, false, categories[row], {}); };
    categoryModel->selected = [this] (int row) {
        category = row;
        refreshPresets();
    };

    presetModel = std::make_unique<ListModel>();
    presetModel->count = [this] { return static_cast<int> (visible.size()); };
    presetModel->paint = [this] (juce::Graphics& g, int row, int w, int h, bool sel) {
        if (row < 0 || row >= static_cast<int> (visible.size()))
            return;
        const auto& e = entries[static_cast<size_t> (visible[static_cast<size_t> (row)])];
        const bool searching = search.getText().trim().isNotEmpty();
        paintRow (g, w, h, sel, e.name == presets.getCurrentName(), e.name, searching ? e.collection + "  /  " + e.category : e.category);
    };
    presetModel->selected = [this] (int row) { load (row, false); };
    presetModel->chosen = [this] (int row) { load (row, true); };

    collectionList.setModel (collectionModel.get());
    categoryList.setModel (categoryModel.get());
    presetList.setModel (presetModel.get());
    for (auto* l : { &collectionList, &categoryList, &presetList })
        addAndMakeVisible (*l);

    search.setFont (Fonts::jost (13.0f, false, 0.02f));
    search.setIndents (12, 9);
    search.onTextChange = [this] { refreshPresets(); };
    search.onReturnKey = [this] {
        if (! visible.empty())
            load (juce::jmax (0, presetList.getSelectedRow()), true);
    };
    search.onEscapeKey = [this] { close(); };
    addAndMakeVisible (search);

    const auto& t = theme();
    const auto button = [this] (const char* text, juce::Colour c, int x, int w, std::function<void()> fn) {
        auto* k = add (std::make_unique<Key> (text, c), { x - 1, card.getBottom() - 65, w + 2, 36 });
        k->toggles = false;
        k->ledPlace = Key::LedPlace::none;
        k->onClick = std::move (fn);
        return k;
    };
    const int x0 = card.getX() + 24;
    button ("SAVE PRESET...", t.orange, x0, 160, [this] {
        close();
        if (actions.save)
            actions.save();
    });
    button ("INSTALL PACK (.ZIP)...", t.cobalt, x0 + 172, 210, [this] {
        close();
        if (actions.install)
            actions.install();
    });
    button ("ADD PRESETS FOLDER...", t.cobalt, x0 + 394, 210, [this] {
        close();
        if (actions.addFolder)
            actions.addFolder();
    });
    button ("OPEN PRESETS FOLDER", t.cobalt, x0 + 616, 210, [this] {
        if (actions.openFolder)
            actions.openFolder();
    });
    button ("CLOSE", t.orange, card.getRight() - 24 - 130, 130, [this] { close(); });
}

PresetPanel::~PresetPanel()
{
    collectionList.setModel (nullptr);
    categoryList.setModel (nullptr);
    presetList.setModel (nullptr);
}

void PresetPanel::resized()
{
    const auto p = card;
    search.setBounds (p.getRight() - 24 - 440, p.getY() + 14, 440, 36);
    collectionList.setBounds (p.getX() + 24, p.getY() + 90, 300, 232);
    categoryList.setBounds (p.getX() + 24, p.getY() + 364, 300, p.getHeight() - 364 - 84);
    presetList.setBounds (p.getX() + 348, p.getY() + 90, p.getWidth() - 348 - 24, p.getHeight() - 90 - 84);
}

void PresetPanel::paintContent (juce::Graphics& g)
{
    const auto p = card.toFloat();
    drawCaption (g, "COLLECTION", { p.getX() + 26.0f, p.getY() + 70.0f, 290.0f, 12.0f });
    drawCaption (g, "CATEGORY", { p.getX() + 26.0f, p.getY() + 344.0f, 290.0f, 12.0f });
    drawCaption (g, juce::String (static_cast<int> (visible.size())) + (visible.size() == 1 ? " PRESET" : " PRESETS"),
                 { p.getX() + 350.0f, p.getY() + 70.0f, 200.0f, 12.0f });
    LayoutScope s (nullptr, "hint");
    drawText (g, u8 ("click: audition  \xc2\xb7  double-click or Enter: load  \xc2\xb7  \xe2\x86\x91 \xe2\x86\x93: step  \xc2\xb7  Esc: close"),
              { p.getRight() - 24.0f - 600.0f, p.getY() + 68.0f, 600.0f, 14.0f }, Fonts::jost (9.5f, false, 0.05f), theme().caption,
              juce::Justification::centredRight);
}

void PresetPanel::openOn (juce::Component& c, const juce::String& cat)
{
    pendingCategory = cat;
    open (c);
}

void PresetPanel::opened()
{
    const auto& t = theme();
    for (auto* l : { &collectionList, &categoryList, &presetList })
        styleList (*l);
    search.setColour (juce::TextEditor::backgroundColourId, t.well);
    search.setColour (juce::TextEditor::outlineColourId, t.wellEdge.darker (t.dark ? 0.0f : 0.08f));
    search.setColour (juce::TextEditor::focusedOutlineColourId, t.orange.withAlpha (0.8f));
    search.setColour (juce::TextEditor::textColourId, t.ink);
    search.setColour (juce::CaretComponent::caretColourId, t.orange);
    search.setTextToShowWhenEmpty ("Search every collection...", t.caption);
    search.applyColourToAllText (t.ink);

    rescan();
    const auto current = presets.getCurrentName();
    collection = 0;
    category = 0;
    if (pendingCategory.isNotEmpty())
    {
        refreshCategories();
        for (int i = 0; i < categories.size(); ++i)
            if (categories[i].equalsIgnoreCase (pendingCategory))
                category = i;
        pendingCategory.clear();
    }
    else
    {
        for (const auto& e : entries)
            if (e.name == current)
            {
                collection = juce::jmax (0, collections.indexOf (e.collection));
                refreshCategories();
                category = juce::jmax (0, categories.indexOf (e.category));
                break;
            }
    }
    collectionModel->silent = categoryModel->silent = true;
    collectionList.updateContent();
    collectionList.selectRow (collection);
    refreshCategories();
    categoryList.selectRow (category);
    collectionModel->silent = categoryModel->silent = false;
    search.clear();
    refreshPresets();
    if (isShowing())
        presetList.grabKeyboardFocus();
}

void PresetPanel::rescan()
{
    entries.clear();
    collections.clear();
    for (int i = 0; i < presets.getNumFactoryPresets(); ++i)
        entries.push_back ({ presets.getFactoryName (i), "FACTORY", presets.getFactoryCategory (i), i, {} });
    collections.add ("FACTORY");

    const auto base = augur5::PresetManager::getUserFolder();
    juce::StringArray packs;
    bool hasLoose = false;
    for (const auto& f : presets.getUserPresets())
    {
        auto parts = juce::StringArray::fromTokens (f.getParentDirectory().getRelativePathFrom (base).replaceCharacter ('\\', '/'), "/", "");
        parts.removeEmptyStrings();
        parts.removeString (".");
        Entry e;
        e.name = f.getFileNameWithoutExtension();
        e.file = f;
        if (parts.isEmpty())
        {
            e.collection = "USER";
            e.category = "USER";
            hasLoose = true;
        }
        else
        {
            e.collection = parts[0];
            e.category = parts.size() > 1 ? parts[1] : juce::String ("ALL");
            packs.addIfNotAlreadyThere (parts[0]);
        }
        entries.push_back (e);
    }
    packs.sort (true);
    collections.addArray (packs);
    if (hasLoose)
        collections.add ("USER");
}

void PresetPanel::refreshCategories()
{
    categories.clear();
    categories.add ("ALL");
    const auto& col = collections[collection];
    juce::StringArray found;
    for (const auto& e : entries)
        if (e.collection == col)
            found.addIfNotAlreadyThere (e.category);
    if (col != "FACTORY")
        found.sort (true);
    categories.addArray (found);
    categoryModel->silent = true;
    categoryList.updateContent();
    categoryList.selectRow (juce::jlimit (0, categories.size() - 1, category));
    categoryModel->silent = false;
}

void PresetPanel::refreshPresets()
{
    visible.clear();
    const auto query = search.getText().trim();
    const auto& col = collections[collection];
    const auto cat = category > 0 ? categories[category] : juce::String();
    for (size_t i = 0; i < entries.size(); ++i)
    {
        const auto& e = entries[i];
        if (query.isNotEmpty())
        {
            if (e.name.containsIgnoreCase (query) || e.category.containsIgnoreCase (query) || e.collection.containsIgnoreCase (query))
                visible.push_back (static_cast<int> (i)); // a search spans every collection
        }
        else if (e.collection == col && (cat.isEmpty() || e.category == cat))
        {
            visible.push_back (static_cast<int> (i));
        }
    }
    presetModel->silent = true;
    presetList.updateContent();
    presetList.deselectAllRows();
    for (size_t r = 0; r < visible.size(); ++r)
        if (entries[static_cast<size_t> (visible[r])].name == presets.getCurrentName())
        {
            presetList.selectRow (static_cast<int> (r));
            break;
        }
    presetModel->silent = false;
    repaint (card.getX(), card.getY() + 60, 360, 30); // the count
}

void PresetPanel::load (int row, bool andClose)
{
    if (row < 0 || row >= static_cast<int> (visible.size()))
        return;
    const auto& e = entries[static_cast<size_t> (visible[static_cast<size_t> (row)])];
    if (e.factory >= 0)
        presets.loadFactory (e.factory);
    else
        presets.loadUser (e.file);
    presetList.repaint();
    if (andClose)
        close();
}

//==============================================================================
// SettingsPanel

namespace
{
// Theme keys that follow the theme chosen anywhere (the footer, another window).
class ThemeKeys final : public juce::Component, public Animated
{
public:
    explicit ThemeKeys (std::function<void (ThemeId)> choose) : group ({ "WHITE", "DARK", "NEON" }, theme().orange, 181, 4)
    {
        addAndMakeVisible (group);
        group.setSelected (static_cast<int> (themeId()));
        group.onChange = [choose = std::move (choose)] (int i) {
            if (choose)
                choose (static_cast<ThemeId> (i));
        };
        setInterceptsMouseClicks (false, true);
    }
    void resized() override { group.setBounds (getLocalBounds()); }
    void animate (float dt) override
    {
        if (group.getSelected() != static_cast<int> (themeId()))
            group.setSelected (static_cast<int> (themeId()));
        group.animate (dt);
    }

private:
    KeyGroup group;
};
} // namespace

SettingsPanel::SettingsPanel (APVTS& state, Actions a) : actions (std::move (a))
{
    title = "SETTINGS";
    card = { 884, 96, 600, 672 };
    const auto& t = theme();
    const int x = card.getX() + 24, w = card.getWidth() - 48;

    const auto key = [this] (const juce::String& text, juce::Colour c, int kx, int ky, int kw) {
        return add (std::make_unique<Key> (text, c), { kx - 1, ky - 1, kw + 2, 30 });
    };
    const auto action = [&] (const juce::String& text, juce::Colour c, int kx, int ky, int kw, std::function<void()> fn) {
        auto* k = key (text, c, kx, ky, kw);
        k->toggles = false;
        k->ledPlace = Key::LedPlace::none;
        k->onClick = std::move (fn);
        return k;
    };

    // WINDOW SIZE: lit at the size in use.
    const float sizes[] { 0.75f, 0.9f, 1.0f, 1.25f, 1.5f, 1.75f, 2.0f };
    for (int i = 0; i < 7; ++i)
    {
        const float sc = sizes[i];
        auto* k = key (juce::String (juce::roundToInt (sc * 100.0f)) + "%", t.orange, x + i * 80, card.getY() + 72, 72);
        k->ledPlace = Key::LedPlace::top;
        k->follow = [this, sc] { return actions.currentScale && std::abs (actions.currentScale() - sc) < 0.005f; };
        k->onChange = [this, sc] (bool) {
            if (actions.setScale)
                actions.setScale (sc);
            refreshBackdrop();
        };
    }
    action ("FIT TO THE SCREEN", t.orange, x, card.getY() + 108, w, [this] {
        if (actions.fitScale)
            actions.fitScale();
        refreshBackdrop();
    });

    // THEME AND MOTION
    add (std::make_unique<ThemeKeys> ([this] (ThemeId id) {
             if (actions.setTheme)
                 actions.setTheme (id);
         }),
         { x, card.getY() + 178, w, 28 });
    const int halfW = (w - 8) / 2;
    auto* motion = key ("REDUCE MOTION", t.cobalt, x, card.getY() + 214, halfW);
    motion->follow = [] { return reducedMotion; };
    motion->onChange = [this] (bool on) {
        if (actions.setReducedMotion)
            actions.setReducedMotion (on);
    };
    motion->setTooltip ("Gentler motion: controls settle at once, the sea slows down");
    auto* ids = key ("SHOW PARAMETER IDS", t.cobalt, x + halfW + 8, card.getY() + 214, halfW);
    ids->follow = [] { return showParameterIds; };
    ids->onChange = [this] (bool on) {
        if (actions.setShowIds)
            actions.setShowIds (on);
    };
    ids->setTooltip ("Each control shows the ID hosts and presets know it by (automation, MIDI mapping)");

    // SOUND QUALITY
    auto* quality = add (std::make_unique<KeyGroup> (juce::StringArray { "ECO", "GREAT", "DIVINE" }, t.cobalt, 181, 4), { x, card.getY() + 284, w, 28 });
    quality->bind (state, P::quality);
    key ("RENDER OFFLINE IN DIVINE", t.cobalt, x, card.getY() + 320, w)->bind (state, P::offline_quality);

    // OSCILLATOR CIRCUIT
    auto* circuit = add (std::make_unique<KeyGroup> (juce::StringArray { "REV 3  (CEM3340)", "REV 1  (SSM2030)" }, t.orange, 274, 4),
                         { x, card.getY() + 390, w, 28 });
    circuit->bind (state, P::osc_model);
    key ("VINTAGE 7-BIT KNOBS", t.amber, x, card.getY() + 426, w)->bind (state, P::vintage_cv);

    // PRESETS
    const int half = (w - 8) / 2;
    action ("SAVE PRESET...", t.orange, x, card.getY() + 496, half, [this] {
        close();
        if (actions.save)
            actions.save();
    });
    action ("INSTALL PACK (.ZIP)...", t.cobalt, x + half + 8, card.getY() + 496, half, [this] {
        close();
        if (actions.install)
            actions.install();
    });
    action ("ADD PRESETS FOLDER...", t.cobalt, x, card.getY() + 532, half, [this] {
        close();
        if (actions.addFolder)
            actions.addFolder();
    });
    action ("OPEN PRESETS FOLDER", t.cobalt, x + half + 8, card.getY() + 532, half, [this] {
        if (actions.openFolder)
            actions.openFolder();
    });
}

void SettingsPanel::paintContent (juce::Graphics& g)
{
    const auto& t = theme();
    const auto p = card.toFloat();
    const float x = p.getX() + 24.0f;
    drawCaption (g, "WINDOW SIZE", { x, p.getY() + 54.0f, 300.0f, 12.0f });
    drawCaption (g, "DISPLAY", { x, p.getY() + 160.0f, 300.0f, 12.0f });
    drawCaption (g, "SOUND QUALITY  (OVERSAMPLING)", { x, p.getY() + 266.0f, 300.0f, 12.0f });
    drawCaption (g, "OSCILLATOR CIRCUIT", { x, p.getY() + 372.0f, 300.0f, 12.0f });
    drawCaption (g, "PRESETS", { x, p.getY() + 478.0f, 300.0f, 12.0f });
    g.setColour (t.slabEdge);
    g.fillRect (x, p.getY() + 586.0f, p.getWidth() - 48.0f, 1.0f);
    {
        LayoutScope s (nullptr, "version");
        drawText (g, juce::String ("AUGUR-5  \"3340\"  v") + JucePlugin_VersionString, { x, p.getY() + 604.0f, 260.0f, 40.0f },
                  Fonts::jost (10.0f, false, 0.15f), t.caption, juce::Justification::centredLeft);
    }
    drawBrand (g, { p.getRight() - 24.0f - 200.0f, p.getY() + 600.0f, 200.0f, 48.0f }, false,
               juce::RectanglePlacement::xRight | juce::RectanglePlacement::yMid);
}

} // namespace augur5::spatial
