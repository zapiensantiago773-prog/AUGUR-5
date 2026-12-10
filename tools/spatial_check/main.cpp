// augur_spatial_check: the AUGUR-5 SPATIAL interface without a host, on the real processor playing a chord.
//   augur_spatial_check --check-layout report.txt                every tab in every theme: text over text or over a
//                                                                 control, squeezed or clipped text, too little room,
//                                                                 too near a section's edge. Exit code = issues.
//   augur_spatial_check --snapshot out.png <theme 0-2> <scale> [tab] [demo]   a picture after 1 s of the chord (tab 6:
//                                                                 PRESETS, 7: SETTINGS; fx<n>: FX page on effect n); demo:
//                                                                 the arpeggiator on and routes in the matrix
//   augur_spatial_check --bench report.txt <scale>               milliseconds per frame: the whole canvas, the horizon
//                                                                 (its own thread in the plugin) and the rest
//   augur_spatial_check --bench-page report.txt <scale> <tab> [native]   each control of a page on its own, demo running:
//                                                                 what a frame costs where only the moving ones repaint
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
int runSnapshot (const juce::String& path, int themeIndex, float scale, int tab, bool demo, int effect)
{
    // Built in WHITE, then switched (as a user does): the picture shows that the controls follow the theme.
    Rig rig (ThemeId::white, demo);
    setTheme (static_cast<ThemeId> (juce::jlimit (0, numThemes - 1, themeIndex)));
    rig.canvas->themeChanged();
    rig.canvas->showTab (juce::jlimit (0, Canvas::numTabs - 1, tab));
    if (effect >= 0)
        rig.canvas->showEffect (effect);
    rig.run (1.0);
    if (tab == Canvas::numTabs)
        rig.canvas->openPresets(); // tab 6: the PRESETS panel
    else if (tab == Canvas::numTabs + 1)
        rig.canvas->openSettings(); // tab 7: the SETTINGS panel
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
        for (size_t i = 0; i < juce::jmin<size_t> (8, costs.size()); ++i)
            text << "  " << costs[i].name << ": " << juce::String (costs[i].total / frames, 3) << " / " << juce::String (costs[i].worst, 3) << "\n";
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
        return runSnapshot (args[1], args[2].getIntValue(), static_cast<float> (args[3].getDoubleValue()), args.size() >= 5 ? args[4].getIntValue() : 0,
                            args.contains ("demo"), effect);
    }
    if (args.size() >= 4 && args[0] == "--profile")
        return runProfile (args[1], static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--upload")
        return runUploadBench (args[1].getIntValue(), args[2].getIntValue());
    if (args.size() >= 4 && args[0] == "--bench-page")
        return runBenchPage (args[1], static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--bench")
        return runBench (args[1], static_cast<float> (args[2].getDoubleValue()));
    if (args.size() >= 5 && args[0] == "--ui-load")
        return runUiLoad (args[1].getDoubleValue(), static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(),
                          juce::jmax (1, args[4].getIntValue()), ! args.contains ("idle"));
    std::cout << "usage: augur_spatial_check --check-layout report.txt | --snapshot out.png theme scale [tab] [demo] | --bench report.txt scale" << std::endl;
    return 2;
}
