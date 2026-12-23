// augur_spatial_check: the AUGUR-5 SPATIAL interface without a host, on the real processor playing a chord.
//   augur_spatial_check --check-layout report.txt                every tab in every theme: text over text or over a
//                                                                 control, squeezed or clipped text, too little room,
//                                                                 too near a section's edge. Exit code = issues.
//   augur_spatial_check --snapshot out.png <theme 0-2> <scale> [tab] [demo] [ids]   a picture after 1 s of the chord (tab 6:
//                                                                 PRESETS, 7: SETTINGS; fx<n>: FX page on effect n); demo:
//                                                                 the arpeggiator on and routes in the matrix; typing=<id>:
//                                                                 the value field a right-click opens on that control
//   augur_spatial_check --bench report.txt <scale>               milliseconds per frame: the whole canvas, the horizon
//                                                                 (its own thread in the plugin) and the rest
//   augur_spatial_check --bench-page report.txt <scale> <tab> [native]   each control of a page on its own, demo running:
//                                                                 what a frame costs where only the moving ones repaint
//   augur_spatial_check --check-controls report.txt              every control used with the mouse: its parameter moves,
//                                                                 one host gesture, defaults, follows the host, a typed
//                                                                 value on a right-click (knobs, bars, faders); every
//                                                                 parameter has a control. Exit code = failures.
//   augur_spatial_check --horizon-probe [dir]                     the horizon's bands for single notes and a chord
//   augur_spatial_check --ui-load <seconds> <scale> <tab> <instances> [idle]   that many instances with their editors
//                                                                 open in real windows: message-thread and process CPU

#include "PluginProcessor.h"
#include "spatial/SpatialEditor.h"
#include "../preset_audit/ThreadCpu.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstdio>
#include <cstring>
#include <iostream>
#include <map>
#include <thread>
#include <typeinfo>
#include <vector>

namespace
{
using namespace augur5::spatial;

// The processor playing C3 E3 G3 C4 E4 (as a host would: blocks of 512 at 48 kHz), the canvas ticking at 30 Hz.
struct Rig
{
    Augur5Processor processor;
    std::unique_ptr<Canvas> canvas;
    juce::AudioBuffer<float> buffer { 2, 512 };
    double samples = 0.0, nextTick = 0.0;

    explicit Rig (ThemeId id, bool demo = false)
    {
        setTheme (id);
        processor.setPlayConfigDetails (0, 2, 48000.0, 512);
        processor.prepareToPlay (48000.0, 512);
        if (demo)
        {
            // The MOD and ARP pages with something to show: the arpeggiator running over the chord, LFO 2 free, and
            // routes of both signs in the matrix (slot 7 one that cannot act: velocity on the one LFO's rate).
            auto& state = processor.getParameters();
            const auto set = [&state] (const juce::String& id, float value) {
                auto* p = state.getParameter (id);
                p->setValueNotifyingHost (p->convertTo0to1 (value));
            };
            set ("arp_on", 1.0f);
            set ("arp_mode", 2.0f);
            set ("arp_oct", 2.0f);
            set ("arp_gate", 0.6f);
            set ("arp_swing", 0.15f);
            set ("lfo2_retrig", 0.0f);
            const float amounts[8] { 0.6f, -0.4f, 0.0f, 0.3f, 0.8f, -0.25f, 0.5f, 0.0f };
            for (int slot = 1; slot <= 8; ++slot)
                set ("mm" + juce::String (slot) + "_amt", amounts[slot - 1]);
            set ("mm7_dst", 7.0f);
        }
        canvas = std::make_unique<Canvas> (processor);
        canvas->buildPanels ({}, {});
        juce::MidiBuffer midi;
        for (int note : { 48, 52, 55, 60, 64 })
            midi.addEvent (juce::MidiMessage::noteOn (1, note, 0.8f), 0);
        block (midi);
    }

    void block (juce::MidiBuffer& midi)
    {
        buffer.clear();
        processor.processBlock (buffer, midi);
        samples += buffer.getNumSamples();
    }

    // Plays for `seconds`, ticking the canvas as the editor's timer would.
    void run (double seconds)
    {
        const double end = samples + seconds * 48000.0;
        while (samples < end)
        {
            juce::MidiBuffer none;
            block (none);
            while (nextTick <= samples)
            {
                canvas->tick (1.0f / 30.0f);
                nextTick += 1600.0;
            }
        }
    }
};

int runCheck (const juce::String& outPath)
{
    int total = 0;
    juce::String all;
    // Built in WHITE, then switched: the controls must follow a theme chosen after they were made.
    Rig rig (ThemeId::white);
    rig.run (0.5);
    for (int th = 0; th < numThemes; ++th)
    {
        setTheme (static_cast<ThemeId> (th));
        rig.canvas->themeChanged();
        for (int tab = 0; tab < Canvas::numTabs; ++tab)
        {
            // The FX page once per effect: each has its own controls.
            for (int effect = 0; effect < (tab == 4 ? fx::count : 1); ++effect)
            {
                rig.canvas->showTab (tab);
                if (tab == 4)
                    rig.canvas->showEffect (effect);
                rig.run (0.1);
                juce::String report;
                const int issues = checkLayout (*rig.canvas, report);
                total += issues;
                all << themeName (static_cast<ThemeId> (th)) << " / tab " << tab << (tab == 4 ? juce::String (" / ") + fx::title (effect) : juce::String())
                    << "\n" << report << "\n";
            }
        }
        // The two panels, over the instrument.
        for (int panel = 0; panel < 2; ++panel)
        {
            if (panel == 0)
                rig.canvas->openPresets();
            else
                rig.canvas->openSettings();
            rig.run (0.1);
            juce::String report;
            const int issues = checkLayout (*rig.canvas, report);
            total += issues;
            all << themeName (static_cast<ThemeId> (th)) << (panel == 0 ? " / PRESETS" : " / SETTINGS") << "\n" << report << "\n";
            rig.canvas->closePanels();
        }
    }
    all << "TOTAL " << total << " issue(s)\n";
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).replaceWithText (all);
    std::cout << "layout: " << total << " issue(s), report in " << outPath << std::endl;
    return total;
}

// tab -1: the horizon screen alone (its pixels at the scale).
int runSnapshot (const juce::String& path, int themeIndex, float scale, int tab, bool demo, int effect, bool effectOn = false,
                 const juce::String& typingId = {})
{
    // Built in WHITE, then switched (as a user does): the picture shows that the controls follow the theme.
    Rig rig (ThemeId::white, demo);
    setTheme (static_cast<ThemeId> (juce::jlimit (0, numThemes - 1, themeIndex)));
    rig.canvas->themeChanged();
    rig.canvas->showTab (juce::jlimit (0, Canvas::numTabs - 1, tab));
    if (effect >= 0)
    {
        rig.canvas->showEffect (effect);
        if (effectOn) // fxon: the effect switched on, its scene lit and moving
            if (auto* p = rig.processor.getParameters().getParameter (fx::onParam (effect)))
                p->setValueNotifyingHost (1.0f);
    }
    if (tab == 5 && demo) // AUGURY with four sounds in the corners and the bird between them
    {
        auto& presets = rig.processor.getPresets();
        auto& augury = rig.processor.getAugury();
        const char* sounds[] { "Warm Horizon", "Sync Lead", "Fat Bass", "Poly Strings" };
        for (int c = 0; c < 4; ++c)
        {
            presets.loadFactory (presets.findFactory (sounds[c]));
            augury.capture (c, sounds[c]);
        }
        augury.beginMorph();
        for (int i = 0; i <= 20; ++i) // a short flight, so the trail shows
        {
            augury.setPosition ({ 0.15f + 0.015f * static_cast<float> (i), 0.2f + 0.02f * static_cast<float> (i) });
            rig.run (1.0 / 30.0);
        }
        augury.endMorph();
    }
    rig.run (1.0);
    if (tab == Canvas::numTabs)
        rig.canvas->openPresets(); // tab 6: the PRESETS panel
    else if (tab == Canvas::numTabs + 1)
        rig.canvas->openSettings(); // tab 7: the SETTINGS panel
    if (typingId.isNotEmpty()) // typing=<id>: the value field a right-click opens on that control
    {
        std::function<juce::Component* (juce::Component&)> find = [&] (juce::Component& c) -> juce::Component* {
            if (c.getComponentID() == typingId)
                return &c;
            for (auto* child : c.getChildren())
                if (child->isVisible())
                    if (auto* hit = find (*child))
                        return hit;
            return nullptr;
        };
        if (auto* c = find (*rig.canvas))
        {
            const auto at = c->getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            c->mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                                            1.0f, 0.0f, 0.0f, 0.0f, 0.0f, c, c, now, at, now, 1, false));
            std::cout << typingId << " at " << rig.canvas->getLocalArea (c, c->getLocalBounds()).toString() << std::endl;
        }
        else
            std::cout << "no control " << typingId << " on this page" << std::endl;
    }
    rig.run (0.2);
    const auto area = tab >= 0 ? rig.canvas->getLocalBounds() : juce::Rectangle<int> (388, 778, 760, 182);
    const auto img = rig.canvas->createComponentSnapshot (area, true, scale);
    juce::File file (juce::File::getCurrentWorkingDirectory().getChildFile (path));
    file.deleteFile();
    juce::FileOutputStream out (file);
    juce::PNGImageFormat png;
    const bool ok = out.openedOk() && png.writeImageToStream (img, out);
    std::cout << (ok ? "wrote " : "FAILED ") << file.getFullPathName() << std::endl;
    return ok ? 0 : 1;
}

// Each control of a page on its own, per frame, the demo playing (arpeggio, routes): in a window only the controls that
// changed repaint, so a frame costs the sum of the moving ones. Software renderer (slower than the host's Direct2D).
int runBenchPage (const juce::String& outPath, float scale, int tab, bool native)
{
    const std::unique_ptr<juce::ImageType> imageType = native ? std::unique_ptr<juce::ImageType> (new juce::NativeImageType())
                                                             : std::unique_ptr<juce::ImageType> (new juce::SoftwareImageType());
    juce::String text;
    for (int th = 0; th < numThemes; ++th)
    {
        Rig rig (static_cast<ThemeId> (th), true);
        rig.canvas->showTab (tab);
        rig.run (0.5);
        juce::Component* page = nullptr;
        for (auto* c : rig.canvas->getChildren())
            if (c->isVisible() && c->getWidth() == Canvas::width && c->getHeight() == Canvas::height)
                page = c;
        if (page == nullptr)
            return 1;
        struct Cost
        {
            juce::String name;
            double total = 0.0, worst = 0.0;
        };
        std::vector<Cost> costs (static_cast<size_t> (page->getNumChildComponents()));
        constexpr int frames = 90;
        for (int f = 0; f < frames; ++f)
        {
            rig.run (1.0 / 30.0);
            for (int i = 0; i < page->getNumChildComponents(); ++i)
            {
                auto* c = page->getChildComponent (i);
                juce::Image img (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (c->getWidth() * scale)), juce::jmax (1, juce::roundToInt (c->getHeight() * scale)),
                                 true, *imageType);
                const auto t0 = juce::Time::getHighResolutionTicks();
                {
                    // Timed to the end of the context: a native renderer submits its work there.
                    juce::Graphics g (img);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    c->paintEntireComponent (g, false);
                }
                const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
                auto& cost = costs[static_cast<size_t> (i)];
                cost.name = juce::String (typeid (*c).name()).fromLastOccurrenceOf (":", false, false) + " " + c->getBounds().toString();
                cost.total += ms;
                cost.worst = juce::jmax (cost.worst, ms);
            }
        }
        std::sort (costs.begin(), costs.end(), [] (const Cost& a, const Cost& b) { return a.total > b.total; });
        text << (native ? "native, " : "software, ") << themeName (static_cast<ThemeId> (th)) << ", tab " << tab << " at " << juce::String (scale, 2)
             << "x, ms per paint (mean / worst):\n";
        for (size_t i = 0; i < std::min (size_t { 8 }, costs.size()); ++i)
            text << "  " << costs[i].name << ": " << juce::String (costs[i].total / frames, 3) << " / " << juce::String (costs[i].worst, 3) << "\n";
    }
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).appendText (text);
    std::cout << text;
    return 0;
}

// --bench-fx report.txt <scale> [native]: each effect's scene, the effect on (moving), NEON (the most bloom): ms per
// paint of the FX page's screen, which repaints every frame while its effect runs.
int runBenchFx (const juce::String& outPath, float scale, bool native)
{
    const std::unique_ptr<juce::ImageType> imageType = native ? std::unique_ptr<juce::ImageType> (new juce::NativeImageType())
                                                             : std::unique_ptr<juce::ImageType> (new juce::SoftwareImageType());
    juce::String text;
    text << (native ? "native" : "software") << ", NEON, FX screen at " << juce::String (scale, 2) << "x, ms per paint (mean / worst):\n";
    for (int fx = 0; fx < fx::count; ++fx)
    {
        Rig rig (ThemeId::neon);
        rig.canvas->showTab (4);
        rig.canvas->showEffect (fx);
        if (auto* p = rig.processor.getParameters().getParameter (fx::onParam (fx)))
            p->setValueNotifyingHost (1.0f);
        rig.run (0.5);
        FxScreen* screen = nullptr;
        std::function<void (juce::Component&)> find = [&] (juce::Component& c) {
            for (auto* child : c.getChildren())
            {
                if (auto* s = dynamic_cast<FxScreen*> (child))
                    screen = s;
                find (*child);
            }
        };
        find (*rig.canvas);
        if (screen == nullptr)
            return 1;
        double total = 0.0, worst = 0.0;
        constexpr int frames = 60;
        for (int f = 0; f < frames; ++f)
        {
            rig.run (1.0 / 30.0);
            juce::Image img (juce::Image::ARGB, juce::roundToInt (screen->getWidth() * scale), juce::roundToInt (screen->getHeight() * scale), true, *imageType);
            const auto t0 = juce::Time::getHighResolutionTicks();
            {
                juce::Graphics g (img);
                g.addTransform (juce::AffineTransform::scale (scale));
                screen->paintEntireComponent (g, false);
            }
            const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
            total += ms;
            worst = juce::jmax (worst, ms);
        }
        text << "  " << fx::title (fx) << ": " << juce::String (total / frames, 3) << " / " << juce::String (worst, 3) << "\n";
    }
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).appendText (text);
    std::cout << text;
    return 0;
}

// The cost of a frame at a pixel scale, all of the canvas repainted (the worst case: in a host only what changed
// repaints). The horizon's picture is rendered on its own thread in the plugin, so it is reported apart.
int runBench (const juce::String& outPath, float scale)
{
    juce::String text;
    for (int th = 0; th < numThemes; ++th)
    {
        Rig rig (static_cast<ThemeId> (th));
        rig.run (0.5);
        juce::Image target (juce::Image::ARGB, juce::roundToInt (Canvas::width * scale), juce::roundToInt (Canvas::height * scale), true,
                            juce::SoftwareImageType());
        horizonProfile = {};
        double total = 0.0, worst = 0.0;
        constexpr int frames = 120, warm = 10;
        for (int i = 0; i < frames + warm; ++i)
        {
            rig.run (1.0 / 30.0);
            if (i == warm)
                horizonProfile = {};
            juce::Graphics g (target);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto t0 = juce::Time::getHighResolutionTicks();
            rig.canvas->paintEntireComponent (g, false);
            const double ms = juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
            if (i >= warm)
            {
                total += ms;
                worst = juce::jmax (worst, ms);
            }
        }
        const double render = (horizonProfile[0] + horizonProfile[1] + horizonProfile[2] + horizonProfile[3]) / frames;
        text << themeName (static_cast<ThemeId> (th)) << " at " << juce::String (scale, 2) << "x: whole canvas " << juce::String (total / frames, 2)
             << " ms mean, " << juce::String (worst, 2) << " ms worst | horizon render " << juce::String (render, 2) << " ms (own thread: "
             << juce::String (render * 30.0 / 10.0, 1) << " % of a core at 30 fps) | message thread " << juce::String (total / frames - render, 2)
             << " ms\n";
    }
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).appendText (text);
    std::cout << text;
    return 0;
}

// Milliseconds to paint each control alone at a scale (mean of 20), most expensive first: where a frame's time goes.
int runProfile (const juce::String& outPath, float scale, int themeIndex, bool native)
{
    // native: the platform's own renderer (Direct2D on Windows, as in a host), else JUCE's software renderer.
    const auto imageType = [native]() -> std::unique_ptr<juce::ImageType> {
        if (native)
            return std::make_unique<juce::NativeImageType>();
        return std::make_unique<juce::SoftwareImageType>();
    };
    Rig rig (static_cast<ThemeId> (juce::jlimit (0, numThemes - 1, themeIndex)));
    rig.run (0.5);
    struct Entry
    {
        double ms;
        juce::String what;
    };
    std::vector<Entry> entries;
    std::function<void (juce::Component&)> visit = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (! child->isVisible())
                continue;
            if (dynamic_cast<Animated*> (child) != nullptr)
            {
                juce::Image target (juce::Image::ARGB, juce::jmax (1, juce::roundToInt (child->getWidth() * scale)),
                                    juce::jmax (1, juce::roundToInt (child->getHeight() * scale)), true, *imageType());
                double total = 0.0;
                for (int i = 0; i < 21; ++i)
                {
                    juce::Graphics g (target);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    const auto t0 = juce::Time::getHighResolutionTicks();
                    child->paintEntireComponent (g, false);
                    if (i > 0)
                        total += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
                }
                const auto b = child->getBoundsInParent();
                entries.push_back ({ total / 20.0, juce::String (typeid (*child).name()).fromLastOccurrenceOf ("::", false, false) + " at " + juce::String (b.getX())
                                                       + "," + juce::String (b.getY()) });
            }
            visit (*child);
        }
    };
    visit (*rig.canvas);
    {
        juce::Image target (juce::Image::ARGB, juce::roundToInt (Canvas::width * scale), juce::roundToInt (Canvas::height * scale), true, *imageType());
        double total = 0.0;
        for (int i = 0; i < 6; ++i)
        {
            juce::Graphics g (target);
            g.addTransform (juce::AffineTransform::scale (scale));
            const auto t0 = juce::Time::getHighResolutionTicks();
            rig.canvas->paint (g);
            if (i > 0)
                total += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
        }
        entries.push_back ({ total / 5.0, "canvas background (cached)" });
    }
    std::sort (entries.begin(), entries.end(), [] (const Entry& a, const Entry& b) { return a.ms > b.ms; });
    double sum = 0.0;
    juce::String text;
    for (const auto& e : entries)
        sum += e.ms;
    text << (native ? "native renderer, " : "software renderer, ") << themeName (static_cast<ThemeId> (themeIndex)) << " at " << juce::String (scale, 2) << "x, " << (int) entries.size() << " parts, sum " << juce::String (sum, 2) << " ms\n";
    for (size_t i = 0; i < entries.size() && i < 30; ++i)
        text << "  " << juce::String (entries[i].ms, 3) << " ms  " << entries[i].what << "\n";
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).appendText (text);
    std::cout << text;
    return 0;
}

// How the horizon's frame reaches a native (Direct2D) context: a software image converted on every draw, against a
// native image kept for the screen and refreshed through BitmapData.
int runUploadBench (int w, int h)
{
    juce::Image softRgb (juce::Image::RGB, w, h, true, juce::SoftwareImageType());
    juce::Image softArgb (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    juce::Image kept (juce::Image::ARGB, w, h, true, juce::NativeImageType());
    juce::Image target (juce::Image::ARGB, w + 8, h + 8, true, juce::NativeImageType());
    const auto time = [&] (auto&& frame) {
        double total = 0.0;
        for (int i = 0; i < 41; ++i)
        {
            const auto t0 = juce::Time::getHighResolutionTicks();
            frame (i);
            if (i > 0)
                total += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
        }
        return total / 40.0;
    };
    const auto touch = [] (juce::Image& img, int i) {
        juce::Image::BitmapData bd (img, juce::Image::BitmapData::writeOnly);
        for (int y = 0; y < bd.height; ++y)
            std::memset (bd.getLinePointer (y), (i * 7 + y) & 255, static_cast<size_t> (bd.width * bd.pixelStride));
    };
    const double a = time ([&] (int i) {
        touch (softRgb, i);
        juce::Graphics g (target);
        g.drawImageAt (softRgb, 4, 4);
    });
    const double b = time ([&] (int i) {
        touch (softArgb, i);
        juce::Graphics g (target);
        g.drawImageAt (softArgb, 4, 4);
    });
    const double c = time ([&] (int i) {
        touch (softArgb, i);
        {
            const juce::Image::BitmapData src (softArgb, juce::Image::BitmapData::readOnly);
            juce::Image::BitmapData dst (kept, juce::Image::BitmapData::writeOnly);
            for (int y = 0; y < h; ++y)
                std::memcpy (dst.getLinePointer (y), src.getLinePointer (y), static_cast<size_t> (w) * 4);
        }
        juce::Graphics g (target);
        g.drawImageAt (kept, 4, 4);
    });
    const double d = time ([&] (int) {
        juce::Graphics g (target);
    });
    std::cout << w << " x " << h << ": software RGB drawn " << juce::String (a, 2) << " ms, software ARGB drawn " << juce::String (b, 2)
              << " ms, kept native refreshed " << juce::String (c, 2) << " ms, empty frame " << juce::String (d, 2) << " ms" << std::endl;
    return 0;
}

// Counts the gestures hosts receive (begin / end), per parameter index.
struct GestureCount final : juce::AudioProcessorListener
{
    std::map<int, int> begins, ends;
    void audioProcessorParameterChanged (juce::AudioProcessor*, int, float) override {}
    void audioProcessorChanged (juce::AudioProcessor*, const ChangeDetails&) override {}
    void audioProcessorParameterChangeGestureBegin (juce::AudioProcessor*, int i) override { ++begins[i]; }
    void audioProcessorParameterChangeGestureEnd (juce::AudioProcessor*, int i) override { ++ends[i]; }
};

juce::MouseEvent mouseAt (juce::Component& c, juce::Point<float> p, juce::Point<float> down, bool dragged, int clicks = 1)
{
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), p, {}, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, down, now,
                             clicks, dragged);
}

// --check-controls: every control of every page (each tab, each effect's editor, SETTINGS) used with the mouse as a
// user uses it: the parameter it carries moves, the host gets one complete gesture, double-click returns a knob, bar
// or fader to its default, and knobs and groups follow a change from the host. Every parameter must have a control
// (MORPH X / Y excepted: the AUGURY field moves them). Exit code = failures.
int runCheckControls (const juce::String& outPath)
{
    Rig rig (ThemeId::white);
    auto& proc = rig.processor;
    auto& state = proc.getParameters();
    auto& canvas = *rig.canvas;
    GestureCount gestures;
    proc.addListener (&gestures);
    juce::StringArray lines;
    int failures = 0, exercised = 0, typedChecked = 0;
    std::map<juce::String, int> seen; // parameter -> controls found
    const auto fail = [&] (const juce::String& where, const juce::String& id, const juce::String& what) {
        lines.add ("FAIL  " + where + "  " + id + ": " + what);
        ++failures;
    };
    const auto visibleIn = [&canvas] (juce::Component* c) {
        for (; c != nullptr && c != &canvas; c = c->getParentComponent())
            if (! c->isVisible())
                return false;
        return c == &canvas;
    };
    const auto settle = [&canvas] { canvas.tick (1.0f / 30.0f); };

    // The typed value (D-072): a right-click opens a field; Return sets the parameter's own text for another value (one
    // complete gesture for the host), Escape leaves the value as it was; the field goes either way.
    const auto typed = [&] (const juce::String& where, juce::Component& c, juce::RangedAudioParameter& p) {
        const auto id = p.getParameterID();
        const int index = p.getParameterIndex();
        const auto field = [&c]() -> juce::TextEditor* { // in the control, or (a fader's) in the section around it
            for (auto* owner : { &c, c.getParentComponent() })
                if (owner != nullptr)
                    for (auto* child : owner->getChildren())
                        if (auto* te = dynamic_cast<ValueEntry*> (child))
                            return te;
            return nullptr;
        };
        const auto rightClick = [&c] {
            const auto at = c.getLocalBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            c.mouseDown (juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), at, juce::ModifierKeys (juce::ModifierKeys::rightButtonModifier),
                                           1.0f, 0.0f, 0.0f, 0.0f, 0.0f, &c, &c, now, at, now, 1, false));
        };
        const auto closed = [] { juce::MessageManager::getInstance()->runDispatchLoopUntil (20); }; // the field goes after its callback
        const float target = p.getValue() < 0.5f ? 0.75f : 0.25f;
        const auto want = p.getText (target, 1024);
        auto text = want; // as a host shows it: with its unit
        if (p.getLabel().isNotEmpty() && ! text.containsIgnoreCase (p.getLabel()))
            text << " " << p.getLabel();
        const int b0 = gestures.begins[index], e0 = gestures.ends[index];
        rightClick();
        auto* te = field();
        if (te == nullptr)
        {
            fail (where, id, "a right-click opens no value field");
            return;
        }
        te->setText (text, false);
        te->onReturnKey();
        closed();
        if (p.getCurrentValueAsText() != want)
            fail (where, id, "typed \"" + text + "\" and Return: shows \"" + p.getCurrentValueAsText() + "\", want \"" + want + "\"");
        if (gestures.begins[index] != b0 + 1 || gestures.ends[index] != e0 + 1)
            fail (where, id, "a typed value is not one complete gesture for the host");
        if (field() != nullptr)
            fail (where, id, "the value field stays after Return");
        const auto before = p.getCurrentValueAsText();
        rightClick();
        if (auto* again = field())
        {
            again->setText (p.getText (1.0f - target, 1024), false);
            again->onEscapeKey();
        }
        closed();
        if (p.getCurrentValueAsText() != before)
            fail (where, id, "Escape changed the value");
        if (field() != nullptr)
            fail (where, id, "the value field stays after Escape");
        ++typedChecked;
    };

    const auto exercise = [&] (const juce::String& where, juce::Component& c, juce::RangedAudioParameter& p) {
        const auto id = p.getParameterID();
        const int index = p.getParameterIndex();
        const float v0 = p.getValue();
        const int b0 = gestures.begins[index], e0 = gestures.ends[index];
        const auto oneGesture = [&] (const juce::String& action) {
            if (gestures.begins[index] != b0 + 1 || gestures.ends[index] != e0 + 1)
                fail (where, id, action + ": the host got " + juce::String (gestures.begins[index] - b0) + " begin / "
                                     + juce::String (gestures.ends[index] - e0) + " end (one each expected)");
        };
        ParamLink link (state, id);
        const auto centre = c.getLocalBounds().toFloat().getCentre();
        ++exercised;
        if (auto* k = dynamic_cast<LedKnob*> (&c))
        {
            const float dy = v0 > 0.5f ? 60.0f : -60.0f; // toward the far end
            const juce::Point<float> start (centre.x, 20.0f);
            k->mouseDown (mouseAt (*k, start, start, false));
            k->mouseDrag (mouseAt (*k, start.translated (0.0f, dy), start, true));
            k->mouseUp (mouseAt (*k, start.translated (0.0f, dy), start, true));
            if (std::abs (p.getValue() - v0) < 0.01f || (dy < 0.0f) != (p.getValue() > v0))
                fail (where, id, "a drag did not move the knob's parameter the right way");
            oneGesture ("drag");
            k->mouseDoubleClick (mouseAt (*k, start, start, false, 2));
            if (std::abs (p.getValue() - p.getDefaultValue()) > 1.0e-3f)
                fail (where, id, "double-click did not return to the default");
            p.setValueNotifyingHost (0.3f);
            settle();
            if (std::abs (k->getValue() - p.getValue()) > 1.0e-3f)
                fail (where, id, "the knob does not follow the host");
            typed (where, c, p);
        }
        else if (auto* bar = dynamic_cast<AmountBar*> (&c))
        {
            const float dx = v0 > 0.5f ? -40.0f : 40.0f;
            bar->mouseDown (mouseAt (*bar, centre, centre, false));
            bar->mouseDrag (mouseAt (*bar, centre.translated (dx, 0.0f), centre, true));
            bar->mouseUp (mouseAt (*bar, centre.translated (dx, 0.0f), centre, true));
            if (std::abs (p.getValue() - v0) < 0.01f || (dx > 0.0f) != (p.getValue() > v0))
                fail (where, id, "a drag did not move the amount the right way");
            oneGesture ("drag");
            bar->mouseDoubleClick (mouseAt (*bar, centre, centre, false, 2));
            if (std::abs (p.getValue() - p.getDefaultValue()) > 1.0e-3f)
                fail (where, id, "double-click did not return to the default");
            typed (where, c, p);
        }
        else if (auto* f = dynamic_cast<Fader3D*> (&c))
        {
            const juce::Point<float> a (centre.x, c.getHeight() * 0.3f), b (centre.x, c.getHeight() * 0.7f);
            f->mouseDown (mouseAt (*f, a, a, false));
            const float high = p.getValue();
            f->mouseDrag (mouseAt (*f, b, a, true));
            f->mouseUp (mouseAt (*f, b, a, true));
            if (! (high > p.getValue() + 0.05f))
                fail (where, id, "the fader does not follow the hand");
            oneGesture ("drag");
            f->mouseDoubleClick (mouseAt (*f, b, b, false, 2));
            if (std::abs (p.getValue() - p.getDefaultValue()) > 1.0e-3f)
                fail (where, id, "double-click did not return to the default");
            typed (where, c, p);
        }
        else if (auto* g = dynamic_cast<KeyGroup*> (&c))
        {
            const int n = g->getItems().size();
            const int target = (link.index() + 1) % juce::jmax (1, n);
            g->mouseDown (mouseAt (*g, g->itemCentre (target), g->itemCentre (target), false));
            if (link.index() != target)
                fail (where, id, "choosing " + g->getItems()[target] + " did not set it");
            oneGesture ("choice");
            link.setIndex ((target + 1) % juce::jmax (1, n));
            settle();
            if (g->getSelected() != link.index())
                fail (where, id, "the group does not follow the host");
        }
        else if (auto* ch = dynamic_cast<Choice*> (&c))
        {
            const int n = link.numSteps();
            const int target = (link.index() + 1) % juce::jmax (1, n);
            menuPickForTools = [target] (const juce::PopupMenu&) { return target + 1; };
            ch->mouseDown (mouseAt (*ch, centre, centre, false));
            menuPickForTools = nullptr;
            if (link.index() != target)
                fail (where, id, "picking item " + juce::String (target + 1) + " of its list did not set it");
            oneGesture ("list");
        }
        else if (auto* vc = dynamic_cast<VoiceCounter*> (&c))
        {
            const int before = link.index();
            const bool up = before + 1 < link.numSteps();
            const juce::Point<float> at (up ? c.getWidth() - 6.0f : 6.0f, centre.y);
            vc->mouseDown (mouseAt (*vc, at, at, false));
            if (link.index() != before + (up ? 1 : -1))
                fail (where, id, juce::String (up ? "+" : "-") + " did not step the count");
            oneGesture ("step");
        }
        else if (auto* key = dynamic_cast<Key*> (&c))
        {
            if (! key->isEnabled())
                fail (where, id, "the key is disabled");
            const bool wasOn = key->isOn();
            key->mouseDown (mouseAt (*key, centre, centre, false));
            key->mouseUp (mouseAt (*key, centre, centre, false));
            settle();
            const bool unchanged = std::abs (p.getValue() - v0) < 1.0e-4f;
            if (unchanged && ! (wasOn && key->isOn())) // a lit key of one-of-several (or the last wave left) stays lit
                fail (where, id, "a click on " + key->getText() + " did not change it");
            if (! unchanged && (gestures.begins[index] < b0 + 1 || gestures.ends[index] != gestures.begins[index] - b0 + e0))
                fail (where, id, "the click is not a complete gesture for the host");
            if (! unchanged && key->isOn() == wasOn)
                fail (where, id, "the key's light did not follow its click");
        }
        else
        {
            --exercised;
            lines.add ("note  " + where + "  " + id + ": a " + juce::String (typeid (c).name()) + " (not exercised)");
        }
        p.setValueNotifyingHost (v0); // as it was, so the next control starts from the same instrument
        settle();
    };

    const auto visit = [&] (const juce::String& where, juce::Component& root) {
        settle();
        std::vector<juce::Component*> found;
        std::function<void (juce::Component&)> walk = [&] (juce::Component& c) {
            for (auto* child : c.getChildren())
            {
                if (child->getComponentID().isNotEmpty() && state.getParameter (child->getComponentID()) != nullptr && visibleIn (child))
                    found.push_back (child);
                walk (*child);
            }
        };
        walk (root);
        for (auto* c : found)
        {
            auto* p = state.getParameter (c->getComponentID());
            ++seen[p->getParameterID()];
            exercise (where, *c, *p);
        }
    };

    const char* tabNames[] { "MAIN", "MOD", "ARP", "VOICE", "FX", "AUGURY" };
    for (int tab = 0; tab < Canvas::numTabs; ++tab)
    {
        canvas.showTab (tab);
        if (tab == 4)
            for (int fx = 0; fx < 9; ++fx)
            {
                canvas.showEffect (fx);
                visit (juce::String ("FX ") + juce::String (fx), canvas);
            }
        else
            visit (tabNames[tab], canvas);
    }
    canvas.openSettings();
    rig.run (0.1);
    visit ("SETTINGS", *canvas.openPanel()); // the instrument behind the panel is out of sight
    canvas.closePanels();
    proc.removeListener (&gestures);

    // What a hand types, beyond the parameter's own text: a bare number is in the unit the bottom of the range shows,
    // "k" is kHz, "s" and "ms" both work on a time, a choice takes the number its name shows.
    const std::pair<const char*, std::pair<const char*, const char*>> handTyped[] {
        { "flt_cutoff", { "1.2k", "1.20 kHz" } },      { "flt_cutoff", { "800", "800.0 Hz" } },
        { "flt_cutoff", { "3.5 kHz", "3.50 kHz" } },   { "fenv_a", { "20", "20 ms" } },
        { "fenv_a", { "0.5 s", "500 ms" } },           { "fenv_a", { "1.5s", "1.50 s" } },
        { "mix_osc1", { "45", "45 %" } },              { "mix_osc1", { "45%", "45 %" } },
        { "flt_env_amt", { "-30", "-30 %" } },         { "amp_level", { "-12", "-12.0 dB" } },
        { "amp_level", { "-inf", "-inf dB" } },        { "fx_reverb_decay", { "4", "4.00 s" } },
        { "fx_echo_time", { "250", "250 ms" } },       { "osc1_freq", { "7 st", "+7 st" } },
        { "osc1_oct", { "1", "+1" } },                 { "flt_slope", { "12", "12 dB" } },
        { "osc1_sync", { "on", "On" } },
    };
    for (const auto& [id, io] : handTyped)
    {
        ParamLink link (state, id);
        if (! ValueEntry::apply (link, io.first))
            fail ("TYPED", id, juce::String ("\"") + io.first + "\" is not taken");
        else if (link.text() != io.second)
            fail ("TYPED", id, juce::String ("\"") + io.first + "\" shows \"" + link.text() + "\", want \"" + io.second + "\"");
        ++typedChecked;
    }
    for (const char* refused : { "abc", "" })
        if (ParamLink link (state, "flt_cutoff"); ValueEntry::apply (link, refused))
            fail ("TYPED", "flt_cutoff", juce::String ("\"") + refused + "\" is taken");

    juce::StringArray missing;
    for (auto* p : proc.AudioProcessor::getParameters())
        if (auto* rp = dynamic_cast<juce::RangedAudioParameter*> (p))
            if (seen.count (rp->getParameterID()) == 0 && ! rp->getParameterID().startsWith ("morph_"))
                missing.add (rp->getParameterID());
    for (const auto& id : missing)
        fail ("-", id, "no control on any page");
    lines.insert (0, juce::String (exercised) + " controls exercised, " + juce::String (static_cast<int> (seen.size())) + " parameters covered of "
                         + juce::String (proc.AudioProcessor::getParameters().size()) + ", " + juce::String (typedChecked)
                         + " typed values (right-click, Return, Escape), " + juce::String (failures) + " failures");
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).replaceWithText (lines.joinIntoString ("\n") + "\n");
    std::cout << lines[0] << std::endl;
    for (int i = 1; i < juce::jmin (lines.size(), 40); ++i)
        std::cout << lines[i] << std::endl;
    return failures;
}

// --horizon-probe [dir]: single notes and a chord through the real processor; the horizon's bands after 1 s of each, as
// numbers, with the bands each note's fundamental falls in. The sea must rise where the notes are.
int runHorizonProbe (const juce::String& outDir)
{
    Augur5Processor processor;
    processor.setPlayConfigDetails (0, 2, 48000.0, 512);
    processor.prepareToPlay (48000.0, 512);
    Canvas canvas (processor);
    HorizonScreen* horizon = nullptr;
    std::function<void (juce::Component&)> find = [&] (juce::Component& c) {
        for (auto* child : c.getChildren())
        {
            if (auto* h = dynamic_cast<HorizonScreen*> (child))
                horizon = h;
            find (*child);
        }
    };
    find (canvas);
    if (horizon == nullptr)
        return 2;
    juce::AudioBuffer<float> buffer (2, 512);
    const auto play = [&] (std::vector<int> notes, double seconds) {
        juce::MidiBuffer midi;
        for (int n : notes)
            midi.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
        double tick = 0.0;
        for (double t = 0.0; t < seconds; t += 512.0 / 48000.0)
        {
            buffer.clear();
            processor.processBlock (buffer, midi);
            midi.clear();
            for (tick += 512.0 / 48000.0; tick >= 1.0 / 30.0; tick -= 1.0 / 30.0)
                canvas.tick (1.0f / 30.0f);
        }
        juce::MidiBuffer off;
        for (int n : notes)
            off.addEvent (juce::MidiMessage::noteOff (1, n), 0);
        buffer.clear();
        processor.processBlock (buffer, off);
    };
    const auto bandOf = [] (double hz) { return 64.0 * std::log (hz / 30.0) / std::log (16000.0 / 30.0); };
    const std::vector<std::vector<int>> cases { { 33 }, { 45 }, { 57 }, { 69 }, { 81 }, { 48, 52, 55 } };
    for (const auto& notes : cases)
    {
        play (notes, 1.0);
        const auto& sp = horizon->getSpectrum();
        std::printf ("notes");
        for (int n : notes)
            std::printf (" %d (%.0f Hz, band %.1f)", n, 440.0 * std::pow (2.0, (n - 69) / 12.0), bandOf (440.0 * std::pow (2.0, (n - 69) / 12.0)));
        std::printf ("\n  ");
        float lo = 1.0f, hi = 0.0f;
        for (int b = 0; b < HorizonScreen::bins; ++b)
        {
            std::printf ("%d", juce::jlimit (0, 9, static_cast<int> (sp[(size_t) b] * 10.0f)));
            lo = juce::jmin (lo, sp[(size_t) b]);
            hi = juce::jmax (hi, sp[(size_t) b]);
        }
        std::printf ("   min %.2f max %.2f\n", lo, hi);
        if (outDir.isNotEmpty()) // the horizon as it looks then
        {
            const auto img = canvas.createComponentSnapshot ({ 388, 778, 760, 182 }, true, 1.5f);
            juce::String name ("horizon");
            for (int n : notes)
                name << "_" << n;
            auto file = juce::File::getCurrentWorkingDirectory().getChildFile (outDir).getChildFile (name + ".png");
            file.getParentDirectory().createDirectory();
            file.deleteFile();
            juce::FileOutputStream out (file);
            juce::PNGImageFormat().writeImageToStream (img, out);
        }
        play ({}, 1.5); // silence between cases
    }
    return 0;
}

// --ui-load <seconds> <scale, 0 = as it opens> <tab> <instances> [idle]: that many plugin instances, each with its
// editor open in a real window, as a host shows them. One real-time audio thread plays a five-note chord on every
// instance in turn (as a host's audio thread does), unless idle. Reports the message thread's CPU (the thread the
// host's own interface runs on, Ableton Live's included), the process minus audio (adds the horizon threads) and audio.
int runUiLoad (double seconds, float scale, int tab, int instances, bool play)
{
    constexpr double sr = 48000.0;
    constexpr int block = 256;
    std::vector<std::unique_ptr<Augur5Processor>> procs;
    for (int i = 0; i < instances; ++i)
    {
        procs.push_back (std::make_unique<Augur5Processor>());
        procs.back()->setPlayConfigDetails (0, 2, sr, block);
        procs.back()->prepareToPlay (sr, block);
    }

    std::atomic<bool> running { true };
    std::atomic<double> audioCpuNow { 0.0 };
    std::thread audio;
    if (play)
        audio = std::thread ([&] {
            juce::AudioBuffer<float> buffer (2, block);
            std::vector<juce::MidiBuffer> midi (procs.size());
            for (auto& m : midi)
                for (const int n : { 48, 52, 55, 60, 64 })
                    m.addEvent (juce::MidiMessage::noteOn (1, n, 0.8f), 0);
            const auto period = std::chrono::microseconds (static_cast<long long> (1.0e6 * block / sr));
            auto next = std::chrono::steady_clock::now();
            while (running.load())
            {
                for (size_t i = 0; i < procs.size(); ++i)
                {
                    buffer.clear();
                    procs[i]->processBlock (buffer, midi[i]);
                    midi[i].clear();
                }
                audioCpuNow = augur::tools::threadCpuSeconds();
                next += period;
                std::this_thread::sleep_until (next);
            }
        });

    std::vector<SpatialEditor*> editors;
    for (int i = 0; i < instances; ++i)
    {
        auto* editor = dynamic_cast<SpatialEditor*> (procs[(size_t) i]->createEditorIfNeeded());
        editor->setScale (scale > 0.0f ? scale : editor->fitScale());
        editor->getCanvas().showTab (tab);
        editor->addToDesktop (juce::ComponentPeer::windowHasTitleBar);
        editor->setTopLeftPosition (20 + 36 * i, 40 + 28 * i); // cascaded: every window keeps a visible edge
        editor->setVisible (true);
        editors.push_back (editor);
    }
    juce::MessageManager::getInstance()->runDispatchLoopUntil (1500); // first paint, caches, settle

    const double wall0 = juce::Time::getMillisecondCounterHiRes();
    const double main0 = augur::tools::threadCpuSeconds(), all0 = augur::tools::processCpuSeconds(), audio0 = audioCpuNow.load();
    juce::MessageManager::getInstance()->runDispatchLoopUntil (static_cast<int> (seconds * 1000.0));
    const double wall = (juce::Time::getMillisecondCounterHiRes() - wall0) * 0.001;
    const double mainCpu = augur::tools::threadCpuSeconds() - main0;
    const double allCpu = augur::tools::processCpuSeconds() - all0;
    const double audioCpu = audioCpuNow.load() - audio0;
    running = false;
    if (audio.joinable())
        audio.join();

    const auto* peer = editors.front()->getPeer();
    std::printf ("ui-load %s, %d instance%s, tab %d, window %.0f%% x display %.0f%%: message thread %5.1f %%, process (minus audio) %5.1f %%, audio %4.1f %%\n",
                 play ? "playing" : "idle", instances, instances == 1 ? "" : "s", tab, editors.front()->getWidth() / 15.36,
                 (peer != nullptr ? peer->getPlatformScaleFactor() : 1.0) * 100.0, 100.0 * mainCpu / wall,
                 100.0 * (allCpu - (play ? audioCpu : 0.0)) / wall, 100.0 * audioCpu / wall);
    for (size_t i = 0; i < editors.size(); ++i)
    {
        editors[i]->setVisible (false);
        editors[i]->removeFromDesktop();
        procs[i]->editorBeingDeleted (editors[i]);
        delete editors[i];
    }
    return 0;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui;
    juce::StringArray args;
    for (int i = 1; i < argc; ++i)
        args.add (juce::String::fromUTF8 (argv[i]));
    if (args.size() >= 1 && args[0] == "--check-layout")
        return runCheck (args.size() >= 2 ? args[1] : juce::String ("spatial_layout.txt"));
    if (args.size() >= 4 && args[0] == "--snapshot")
    {
        int effect = -1; // fx<n>: the FX page's editor for effect n
        for (const auto& a : args)
            if (a.startsWith ("fx") && a.substring (2).containsOnly ("0123456789") && a.length() > 2)
                effect = a.substring (2).getIntValue();
        showParameterIds = args.contains ("ids"); // ids: SHOW PARAMETER IDS on
        juce::String typing; // typing=<id>: the value field open on that control
        for (const auto& a : args)
            if (a.startsWith ("typing="))
                typing = a.fromFirstOccurrenceOf ("=", false, false);
        return runSnapshot (args[1], args[2].getIntValue(), static_cast<float> (args[3].getDoubleValue()), args.size() >= 5 ? args[4].getIntValue() : 0,
                            args.contains ("demo"), effect, args.contains ("fxon"), typing);
    }
    if (args.size() >= 4 && args[0] == "--profile")
        return runProfile (args[1], static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--upload")
        return runUploadBench (args[1].getIntValue(), args[2].getIntValue());
    if (args.size() >= 4 && args[0] == "--bench-page")
        return runBenchPage (args[1], static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--bench-fx")
        return runBenchFx (args[1], static_cast<float> (args[2].getDoubleValue()), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--bench")
        return runBench (args[1], static_cast<float> (args[2].getDoubleValue()));
    if (args.size() >= 1 && args[0] == "--check-controls")
        return runCheckControls (args.size() >= 2 ? args[1] : juce::String ("spatial_controls.txt"));
    if (args.size() >= 1 && args[0] == "--horizon-probe")
        return runHorizonProbe (args.size() >= 2 ? args[1] : juce::String());
    if (args.size() >= 5 && args[0] == "--ui-load")
        return runUiLoad (args[1].getDoubleValue(), static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(),
                          juce::jmax (1, args[4].getIntValue()), ! args.contains ("idle"));
    std::cout << "usage: augur_spatial_check --check-layout report.txt | --snapshot out.png theme scale [tab] [demo] | --bench report.txt scale" << std::endl;
    return 2;
}
