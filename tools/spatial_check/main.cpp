// augur_spatial_check: the AUGUR-5 SPATIAL interface without a host, on the real processor playing a chord.
//   augur_spatial_check --check-layout report.txt                every tab in every theme: text over text or over a
//                                                                 control, squeezed or clipped text, too little room,
//                                                                 too near a section's edge. Exit code = issues.
//   augur_spatial_check --snapshot out.png <theme 0-2> <scale> [tab]   a picture after 1 s of the chord
//   augur_spatial_check --bench report.txt <scale>               milliseconds per frame: the whole canvas, the horizon
//                                                                 (its own thread in the plugin) and the rest

#include "PluginProcessor.h"
#include "spatial/SpatialEditor.h"

#include <cstring>
#include <iostream>
#include <typeinfo>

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

    explicit Rig (ThemeId id)
    {
        setTheme (id);
        processor.setPlayConfigDetails (0, 2, 48000.0, 512);
        processor.prepareToPlay (48000.0, 512);
        canvas = std::make_unique<Canvas> (processor);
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
            rig.canvas->showTab (tab);
            rig.run (0.1);
            juce::String report;
            const int issues = checkLayout (*rig.canvas, report);
            total += issues;
            all << themeName (static_cast<ThemeId> (th)) << " / tab " << tab << "\n" << report << "\n";
        }
    }
    all << "TOTAL " << total << " issue(s)\n";
    juce::File (juce::File::getCurrentWorkingDirectory().getChildFile (outPath)).replaceWithText (all);
    std::cout << "layout: " << total << " issue(s), report in " << outPath << std::endl;
    return total;
}

// tab -1: the horizon screen alone (its pixels at the scale).
int runSnapshot (const juce::String& path, int themeIndex, float scale, int tab)
{
    // Built in WHITE, then switched (as a user does): the picture shows that the controls follow the theme.
    Rig rig (ThemeId::white);
    setTheme (static_cast<ThemeId> (juce::jlimit (0, numThemes - 1, themeIndex)));
    rig.canvas->themeChanged();
    rig.canvas->showTab (juce::jmax (0, tab));
    rig.run (1.0);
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
        return runSnapshot (args[1], args[2].getIntValue(), static_cast<float> (args[3].getDoubleValue()), args.size() >= 5 ? args[4].getIntValue() : 0);
    if (args.size() >= 4 && args[0] == "--profile")
        return runProfile (args[1], static_cast<float> (args[2].getDoubleValue()), args[3].getIntValue(), args.contains ("native"));
    if (args.size() >= 3 && args[0] == "--upload")
        return runUploadBench (args[1].getIntValue(), args[2].getIntValue());
    if (args.size() >= 3 && args[0] == "--bench")
        return runBench (args[1], static_cast<float> (args[2].getDoubleValue()));
    std::cout << "usage: augur_spatial_check --check-layout report.txt | --snapshot out.png theme scale [tab] | --bench report.txt scale" << std::endl;
    return 2;
}
