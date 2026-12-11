#include "Screens.h"

#include "../ParameterLayout.h"
#include "../Parameters.h"
#include "Engine/SynthParams.h"

#include <cmath>

// The screens of the MOD, ARP and VOICE pages: LFO 2, the matrix map, the arpeggiator's steps and the keyboard.
namespace augur5::spatial
{

namespace
{
namespace P = augur5::params;

// A stable value in [-1, 1) for an integer (the random waves' steps, the same on every paint).
float hashBipolar (int n) noexcept
{
    auto x = static_cast<juce::uint32> (n) * 2654435761u + 0x9e3779b9u;
    x ^= x >> 15;
    x *= 0x2c1b3c6du;
    x ^= x >> 12;
    return static_cast<float> (x & 0xffffu) / 32768.0f - 1.0f;
}

// A line of light: a wide faint stroke, then the line.
void strokeLight (juce::Graphics& g, const juce::Path& p, juce::Colour c, float width, float bloom = 1.0f)
{
    g.setColour (c.withAlpha (0.18f * bloom));
    g.strokePath (p, juce::PathStrokeType (width + 4.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (c);
    g.strokePath (p, juce::PathStrokeType (width, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

juce::String noteName (int note) { return juce::MidiMessage::getMidiNoteName (note, true, true, 3); }
} // namespace

//==============================================================================
// LfoScreen

LfoScreen::LfoScreen (APVTS& state, const LiveState& l)
    : rate (state, P::lfo2_rate), wave (state, P::lfo2_wave), sync (state, P::lfo2_sync), retrig (state, P::lfo2_retrig), division (state, P::lfo2_div),
      live (l)
{
    setInterceptsMouseClicks (false, false);
    seenNoteOns = live.noteOns;
}

float LfoScreen::shape (int w, double ph) const
{
    // The engine's own waves (PolyLfo): the sine is a cubic-shaped triangle, both start at the bottom; S&H holds one
    // value per cycle, SMOOTH glides to it.
    const auto f = static_cast<float> (ph - std::floor (ph));
    const int c = static_cast<int> (std::floor (ph));
    switch (w)
    {
        case 0:
        {
            const float x = f < 0.5f ? f * 4.0f - 1.0f : 3.0f - f * 4.0f;
            return x * (1.5f - 0.5f * x * x);
        }
        case 1: return 1.0f - 4.0f * std::abs (f - 0.5f);
        case 2: return 2.0f * f - 1.0f;
        case 3: return 1.0f - 2.0f * f;
        case 4: return f < 0.5f ? 1.0f : -1.0f;
        case 5: return hashBipolar (c);
        default:
        {
            const float t = f * f * (3.0f - 2.0f * f);
            const float a = hashBipolar (c - 1), b = hashBipolar (c);
            return a + (b - a) * t;
        }
    }
}

void LfoScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "lfo 2 screen");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto colour = emissive (t.teal);
    const int w = juce::jlimit (0, 6, wave.index());
    const auto plot = juce::Rectangle<float> (r.getX() + 10.0f, r.getY() + 24.0f, r.getWidth() - 20.0f, r.getHeight() - 34.0f);
    const float amp = plot.getHeight() * 0.46f;

    // The screen and two cycles of the wave: drawn once per wave, rate and theme.
    layer.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 8.0f);
        drawText (cg, wave.choices()[w], { r.getX() + 10.0f, r.getY() + 6.0f, 90.0f, 12.0f }, Fonts::jost (8.5f, true, 0.16f), t.screenText,
                  juce::Justification::centredLeft);
        drawText (cg, shownRate, { r.getRight() - 110.0f, r.getY() + 6.0f, 100.0f, 12.0f }, Fonts::mono (8.0f), t.screenCaption,
                  juce::Justification::centredRight);
        cg.setColour (t.screenGrid);
        cg.fillRect (plot.getX(), plot.getCentreY(), plot.getWidth(), 1.0f);
        cg.fillRect (plot.getCentreX(), plot.getY(), 1.0f, plot.getHeight());
        const bool stepped = w == 4 || w == 5;
        juce::Path p;
        constexpr int n = 240;
        for (int i = 0; i <= n; ++i)
        {
            const float x = plot.getX() + plot.getWidth() * static_cast<float> (i) / n;
            const float y = plot.getCentreY() - amp * shape (w, 2.0 * i / n);
            if (i == 0)
                p.startNewSubPath (x, y);
            else if (stepped)
            {
                // Square and S&H: vertical edges where the value jumps.
                const float prevY = plot.getCentreY() - amp * shape (w, 2.0 * (i - 1) / n);
                if (std::abs (prevY - y) > 1.0f)
                    p.lineTo (x, prevY);
                p.lineTo (x, y);
            }
            else
                p.lineTo (x, y);
        }
        juce::Graphics::ScopedSaveState s (cg);
        cg.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        strokeLight (cg, p, colour, 1.6f);
    });

    // Where the wave is now.
    if (shownPhase >= 0.0f)
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        const double at = static_cast<double> (cycle) + static_cast<double> (shownPhase); // 0..2 cycles
        const float x = plot.getX() + plot.getWidth() * static_cast<float> (at / 2.0);
        const float y = plot.getCentreY() - amp * shape (w, at);
        g.setColour (colour.withAlpha (0.22f));
        g.fillRect (x, plot.getY(), 1.0f, plot.getHeight());
        drawGlow (g, { x, y }, 13.0f, colour, 0.95f);
        g.setColour (colour);
        g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (x - 1.3f, y - 1.3f, 2.6f, 2.6f);
    }
    drawScreenGlass (g, r, 8.0f);
}

void LfoScreen::animate (float dt)
{
    const bool synced = sync.index() == 1;
    const int div = juce::jlimit (0, static_cast<int> (augur::lfoDivisionBeats.size()) - 1, division.index());
    const double hz = synced ? juce::jlimit (20.0, 400.0, live.tempo) / 60.0 / static_cast<double> (augur::lfoDivisionBeats[static_cast<size_t> (div)])
                             : static_cast<double> (rate.value());
    const auto rateText = synced ? juce::String (augur::lfoDivisionNames[static_cast<size_t> (div)]) + "  SYNC" : rate.text();

    if (retrig.index() == 1)
    {
        // Retriggered: each key starts the wave again (as every new voice does).
        if (live.noteOns != seenNoteOns)
        {
            seenNoteOns = live.noteOns;
            phase = 0.0f;
            cycle = 0;
        }
        phase += static_cast<float> (hz * dt * (reducedMotion ? 0.25 : 1.0));
        if (phase >= 1.0f)
        {
            cycle = (cycle + 1) % 2;
            phase -= std::floor (phase);
        }
    }
    else
    {
        // Free: the engine's own phase (the dot moves on to the second cycle drawn when it wraps).
        const float p = live.lfo2Phase;
        if (p < lastPhase - 0.5f)
            cycle = (cycle + 1) % 2;
        phase = p;
    }
    lastPhase = phase;

    const int w = wave.index();
    if (w == shownWave && std::abs (phase - shownPhase) < 0.002f && rateText == shownRate)
        return;
    if (w != shownWave || rateText != shownRate)
        layer = {};
    shownWave = w;
    shownPhase = phase;
    shownRate = rateText;
    repaint();
}

//==============================================================================
// MatrixScreen

MatrixScreen::MatrixScreen (APVTS& state)
{
    setInterceptsMouseClicks (false, false);
    for (int slot = 1; slot <= P::kNumMatrixSlots; ++slot)
    {
        links.emplace_back (state, P::mmSrc (slot));
        links.emplace_back (state, P::mmDst (slot));
        links.emplace_back (state, P::mmAmt (slot));
    }
    links.emplace_back (state, P::lfo_amount);
}

void MatrixScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "matrix map");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto& sources = matrixSourceNames();
    const auto& dests = matrixDestNames();
    const auto area = r.reduced (12.0f, 0.0f);
    const float srcLabelY = r.getY() + 26.0f, srcDotY = r.getY() + 46.0f;
    const float dstLabelY = r.getBottom() - 20.0f, dstDotY = r.getBottom() - 30.0f;
    const float srcW = area.getWidth() / static_cast<float> (sources.size());
    const float dstW = area.getWidth() / static_cast<float> (dests.size());
    const auto srcX = [&] (int i) { return area.getX() + srcW * (static_cast<float> (i) + 0.5f); };
    const auto dstX = [&] (int i) { return area.getX() + dstW * (static_cast<float> (i) + 0.5f); };
    const auto warm = emissive (t.orange), cold = emissive (t.cobalt);

    struct Route
    {
        int slot, src, dst;
        float amt;
        bool active;
        int twin; // earlier routes with the same source and destination (their badges sit apart)
    };
    // A route does nothing when the engine cannot apply it (a per-voice source on the one LFO's rate), or when its
    // source is the LFO with LFO AMOUNT at 0 (that amount scales every use of the LFO).
    const bool lfoSilent = links.back().value() < 0.001f;
    bool anyRateNote = false, anyLfoNote = false;
    std::vector<Route> routes;
    std::vector<bool> srcUsed (static_cast<size_t> (sources.size())), dstUsed (static_cast<size_t> (dests.size()));
    for (int s = 0; s < P::kNumMatrixSlots; ++s)
    {
        const auto base = static_cast<size_t> (s * 3);
        const int src = juce::jlimit (0, sources.size() - 1, links[base].index());
        const int dst = juce::jlimit (0, dests.size() - 1, links[base + 1].index());
        const float amt = links[base + 2].value();
        if (std::abs (amt) < 0.005f)
            continue;
        const bool engineOk = augur::isMatrixRouteActive (static_cast<augur::ModSource> (src), static_cast<augur::ModDest> (dst));
        const bool lfoOk = ! (lfoSilent && static_cast<augur::ModSource> (src) == augur::ModSource::Lfo);
        anyRateNote = anyRateNote || ! engineOk;
        anyLfoNote = anyLfoNote || ! lfoOk;
        int twin = 0;
        for (const auto& earlier : routes)
            twin += earlier.src == src && earlier.dst == dst ? 1 : 0;
        routes.push_back ({ s + 1, src, dst, amt, engineOk && lfoOk, twin });
        if (engineOk && lfoOk)
        {
            srcUsed[static_cast<size_t> (src)] = true;
            dstUsed[static_cast<size_t> (dst)] = true;
        }
    }

    // The screen, the two rails, their names and a light per place in use: drawn again only when those change.
    juce::String key;
    for (bool u : srcUsed)
        key << (u ? '1' : '0');
    key << '/';
    for (bool u : dstUsed)
        key << (u ? '1' : '0');
    key << (anyRateNote ? 'r' : '-') << (anyLfoNote ? 'l' : '-') << (routes.empty() ? 'e' : '-');
    if (key != layerKey)
    {
        layer = {};
        layerKey = key;
    }
    layer.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 10.0f);
        cg.setColour (t.screenGrid);
        cg.fillRect (area.getX(), srcDotY, area.getWidth(), 1.0f);
        cg.fillRect (area.getX(), dstDotY, area.getWidth(), 1.0f);
        const auto place = [&] (float x, float y, juce::Colour c, bool used) {
            if (used)
                drawGlow (cg, { x, y + 0.5f }, 9.0f, c, 0.9f);
            cg.setColour (used ? c : t.screenGrid.brighter (0.4f));
            cg.fillEllipse (x - 3.0f, y - 2.5f, 6.0f, 6.0f);
        };
        for (int i = 0; i < sources.size(); ++i)
        {
            const bool used = srcUsed[static_cast<size_t> (i)];
            drawText (cg, sources[i], { srcX (i) - srcW * 0.5f + 2.0f, srcLabelY, srcW - 4.0f, 12.0f }, Fonts::jost (8.0f, true, 0.08f),
                      used ? t.screenText : t.screenCaption, juce::Justification::centred);
            place (srcX (i), srcDotY, warm, used);
        }
        for (int i = 0; i < dests.size(); ++i)
        {
            const bool used = dstUsed[static_cast<size_t> (i)];
            drawText (cg, dests[i], { dstX (i) - dstW * 0.5f + 1.0f, dstLabelY, dstW - 2.0f, 12.0f }, Fonts::jost (8.0f, true, 0.02f),
                      used ? t.screenText : t.screenCaption, juce::Justification::centred);
            place (dstX (i), dstDotY, cold, used);
        }
        if (routes.empty())
            drawText (cg, "NO ROUTES YET: SET AN AMOUNT IN THE MATRIX ABOVE", { r.getX(), r.getCentreY() - 8.0f, r.getWidth(), 16.0f },
                      Fonts::jost (9.5f, true, 0.16f), t.screenCaption, juce::Justification::centred);
        // Why a dashed route does nothing, along the top of the screen.
        juce::StringArray notes;
        if (anyRateNote)
            notes.add ("LFO RATE FOLLOWS ONLY MOD WHEEL AND AFTERTOUCH (ONE LFO FOR ALL VOICES)");
        if (anyLfoNote)
            notes.add ("LFO AMOUNT IS AT 0 (MAIN, LFO)");
        if (! notes.isEmpty())
            drawText (cg, "DASHED = NO EFFECT:  " + notes.joinIntoString ("  /  "), { r.getX() + 14.0f, r.getY() + 7.0f, r.getWidth() - 28.0f, 12.0f },
                      Fonts::jost (8.0f, true, 0.1f), t.screenCaption, juce::Justification::centredRight);
    });

    // Inactive routes first (under the others), dashed; then the working ones, as thick as their amount.
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        for (const bool drawActive : { false, true })
            for (const auto& rt : routes)
            {
                if (rt.active != drawActive)
                    continue;
                const juce::Point<float> a (srcX (rt.src), srcDotY + 5.0f), b (dstX (rt.dst), dstDotY - 4.0f);
                const float midY = (a.y + b.y) * 0.5f;
                juce::Path p;
                p.startNewSubPath (a);
                p.cubicTo (a.x, midY, b.x, midY, b.x, b.y);
                const float mag = std::abs (rt.amt);
                const auto c = ! rt.active ? t.screenCaption : (rt.amt > 0.0f ? warm : cold);
                if (rt.active)
                    strokeLight (g, p, c.withAlpha (0.55f + 0.45f * mag), 0.9f + 1.8f * mag, 0.6f + mag);
                else
                {
                    juce::Path dashed;
                    const float dashes[] { 4.0f, 4.0f };
                    juce::PathStrokeType (1.0f).createDashedStroke (dashed, p, dashes, 2);
                    g.setColour (c);
                    g.fillPath (dashed);
                }
                const float along = 0.5f + (rt.twin % 2 == 1 ? -1.0f : 1.0f) * 0.13f * static_cast<float> ((rt.twin + 1) / 2);
                const auto mid = p.getPointAlongPath (p.getLength() * juce::jlimit (0.15f, 0.85f, along));
                g.setColour (t.screenBottom);
                g.fillEllipse (mid.x - 8.5f, mid.y - 8.5f, 17.0f, 17.0f);
                g.setColour (c);
                g.drawEllipse (mid.x - 8.5f, mid.y - 8.5f, 17.0f, 17.0f, 1.2f);
                drawText (g, juce::String (rt.slot), { mid.x - 8.0f, mid.y - 7.0f, 16.0f, 14.0f }, Fonts::mono (8.0f), rt.active ? t.screenText : c,
                          juce::Justification::centred);
            }
    }

    drawScreenGlass (g, r, 10.0f);
}

void MatrixScreen::animate (float)
{
    std::vector<float> now;
    now.reserve (links.size());
    for (const auto& l : links)
        now.push_back (l.normalised());
    if (now == shown)
        return;
    shown = std::move (now);
    repaint();
}

//==============================================================================
// ArpScreen

ArpScreen::ArpScreen (APVTS& state, const LiveState& l)
    : on (state, P::arp_on), mode (state, P::arp_mode), octaves (state, P::arp_oct), rate (state, P::arp_rate), gate (state, P::arp_gate),
      swing (state, P::arp_swing), live (l)
{
    setInterceptsMouseClicks (false, false);
    notes.fill (-1);
    seenCount = live.arpCount;
}

double ArpScreen::stepSeconds() const
{
    const double beats = augur::arpRateBeats[static_cast<size_t> (juce::jlimit (0, 7, rate.index()))];
    return beats * 60.0 / juce::jlimit (20.0, 400.0, live.tempo);
}

void ArpScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "arp screen");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    const auto colour = emissive (t.orange);
    const float gateLen = juce::jlimit (0.02f, 1.0f, gate.value()), swingAmt = juce::jlimit (0.0f, 0.5f, swing.value());
    const bool arpOn = on.index() == 1;
    const auto plot = juce::Rectangle<float> (r.getX() + 16.0f, r.getY() + 32.0f, r.getWidth() - 32.0f, r.getHeight() - 46.0f);
    const float colW = plot.getWidth() / 16.0f;

    // The screen, what it is doing and its clock, and the grid: drawn again only when the header changes.
    const juce::String state = running ? "PLAYING" : (arpOn ? "HOLD KEYS TO PLAY  /  PREVIEW OVER C E G" : "ARP OFF  /  PREVIEW OVER C E G");
    const juce::String clock = rate.choices()[juce::jlimit (0, 7, rate.index())] + "  /  " + juce::String (juce::roundToInt (live.tempo)) + " BPM";
    if (state + clock != layerKey)
    {
        layer = {};
        layerKey = state + clock;
    }
    layer.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        drawScreen (cg, r, 10.0f);
        drawText (cg, state, { r.getX() + 16.0f, r.getY() + 9.0f, 360.0f, 13.0f }, Fonts::jost (8.5f, true, 0.16f), running ? colour : t.screenCaption,
                  juce::Justification::centredLeft);
        drawText (cg, clock, { r.getRight() - 196.0f, r.getY() + 9.0f, 180.0f, 13.0f }, Fonts::mono (8.5f), t.screenCaption,
                  juce::Justification::centredRight);
        for (int i = 0; i <= 16; ++i)
        {
            cg.setColour (i % 4 == 0 ? t.screenGrid.brighter (0.35f) : t.screenGrid);
            cg.fillRect (plot.getX() + colW * static_cast<float> (i), plot.getY(), 1.0f, plot.getHeight());
        }
    });

    // The notes: the last sixteen steps as they played, or the settings' pattern over C E G.
    std::array<int, 16> seq {};
    int lo = 0, hi = 0;
    if (running)
    {
        seq = notes;
        lo = 127;
        hi = 0;
        for (int n : notes)
            if (n >= 0)
            {
                lo = juce::jmin (lo, n);
                hi = juce::jmax (hi, n);
            }
        if (lo > hi)
            lo = hi = 60;
    }
    else
    {
        const int oct = juce::jlimit (1, 4, octaves.index() + 1);
        std::vector<int> up;
        for (int o = 0; o < oct; ++o)
            for (const int n : { 0, 4, 7 })
                up.push_back (60 + n + 12 * o);
        std::vector<int> order;
        switch (mode.index())
        {
            case 0: order = up; break;
            case 1: order.assign (up.rbegin(), up.rend()); break;
            case 2:
                order = up;
                for (int i = static_cast<int> (up.size()) - 2; i >= 1; --i)
                    order.push_back (up[static_cast<size_t> (i)]);
                break;
            case 3:
            {
                juce::Random rng (7);
                for (int i = 0; i < 16; ++i)
                    order.push_back (up[static_cast<size_t> (rng.nextInt (static_cast<int> (up.size())))]);
                break;
            }
            default:
                for (int o = 0; o < oct; ++o)
                    for (const int n : { 0, 7, 4 })
                        order.push_back (60 + n + 12 * o);
                break;
        }
        for (size_t i = 0; i < 16; ++i)
            seq[i] = order[i % order.size()];
        lo = 60;
        hi = up.back();
    }
    const int span = juce::jmax (12, hi - lo);
    const int bottom = lo - (span - (hi - lo)) / 2 - 1;
    const float rowH = plot.getHeight() / static_cast<float> (span + 3);
    const auto yOf = [&] (int note) { return plot.getBottom() - rowH * (static_cast<float> (note - bottom) + 0.5f); };

    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        if (running && column >= 0)
        {
            // The playhead: a soft band over the current step.
            const float x = plot.getX() + colW * static_cast<float> (column);
            g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.0f), 0.0f, plot.getY(), colour.withAlpha (0.12f), 0.0f, plot.getBottom(), false));
            g.fillRect (x, plot.getY(), colW, plot.getHeight());
        }
        for (int i = 0; i < 16; ++i)
        {
            const int n = seq[static_cast<size_t> (i)];
            if (n < 0)
                continue;
            const float x = plot.getX() + colW * (static_cast<float> (i) + (i % 2 == 1 ? swingAmt : 0.0f));
            const float y = yOf (n);
            const juce::Rectangle<float> bar (x + 2.0f, y - 3.5f, juce::jmax (4.0f, colW * gateLen - 4.0f), 7.0f);
            const bool current = running && i == column;
            const int age = running ? (column - i + 16) % 16 : 0;
            if (current)
            {
                drawGlow (g, bar.getCentre(), 20.0f, colour, 0.9f);
                g.setColour (colour);
                g.fillRoundedRectangle (bar, 3.5f);
                g.setColour (juce::Colours::white.withAlpha (0.8f));
                g.fillRoundedRectangle (bar.reduced (2.0f, 2.5f), 1.0f);
            }
            else
            {
                const float alpha = running ? juce::jmax (0.25f, 0.85f - 0.045f * static_cast<float> (age)) : 0.45f;
                g.setColour ((running ? colour : t.screenText).withAlpha (alpha));
                g.fillRoundedRectangle (bar, 3.5f);
            }
        }
        if (running && column >= 0 && notes[static_cast<size_t> (column)] >= 0)
        {
            // The note playing now, beside its bar.
            const int n = notes[static_cast<size_t> (column)];
            const float x = plot.getX() + colW * (static_cast<float> (column) + (column % 2 == 1 ? swingAmt : 0.0f));
            const bool left = column > 11;
            drawText (g, noteName (n), { left ? x - 46.0f : x + colW * gateLen + 2.0f, yOf (n) - 6.0f, 42.0f, 12.0f }, Fonts::mono (8.5f), t.screenText,
                      left ? juce::Justification::centredRight : juce::Justification::centredLeft);
        }
    }
    drawScreenGlass (g, r, 10.0f);
}

void ArpScreen::animate (float dt)
{
    bool changed = false;
    sinceStep += dt;
    if (live.arpCount != seenCount)
    {
        const auto advanced = live.arpCount - seenCount;
        seenCount = live.arpCount;
        if (! running)
        {
            notes.fill (-1); // a new arpeggio: a clean row
            column = -1;
        }
        column = (column + static_cast<int> (juce::jmin<std::uint32_t> (advanced, 16u))) % 16;
        notes[static_cast<size_t> (column)] = live.arpNote;
        sinceStep = 0.0f;
        running = true;
        changed = true;
    }
    const bool nowRunning = on.index() == 1 && sinceStep < static_cast<float> (2.0 * stepSeconds()) + 0.3f;
    if (nowRunning != running)
    {
        running = nowRunning;
        changed = true;
    }
    const std::array<float, 6> settings { on.normalised(), mode.normalised(), octaves.normalised(), rate.normalised(), gate.normalised(), swing.normalised() };
    if (settings != shownSettings)
    {
        shownSettings = settings;
        changed = true;
    }
    if (changed)
        repaint();
}

//==============================================================================
// PianoKeys

PianoKeys::PianoKeys (const LiveState& l, std::function<void (int, float, bool)> s) : live (l), send (std::move (s))
{
    setRepaintsOnMouseActivity (false);
}

bool PianoKeys::isBlack (int note) noexcept
{
    const int pc = note % 12;
    return pc == 1 || pc == 3 || pc == 6 || pc == 8 || pc == 10;
}

void PianoKeys::setLowestOctave (int octave)
{
    lowestOctave = juce::jlimit (-1, 5, octave);
    bed = {};
    repaint();
}

juce::Rectangle<float> PianoKeys::keyBounds (int note) const
{
    const int whiteCount = numOctaves * 7 + 1;
    const float ww = static_cast<float> (getWidth()) / static_cast<float> (whiteCount);
    const float h = static_cast<float> (getHeight());
    static constexpr int whiteIndex[12] { 0, 0, 1, 1, 2, 3, 3, 4, 4, 5, 5, 6 };
    const int rel = note - firstNote();
    const float x = static_cast<float> ((rel / 12) * 7 + whiteIndex[rel % 12]) * ww;
    if (! isBlack (note))
        return { x, 0.0f, ww, h };
    const float bw = ww * 0.6f;
    return { x + ww - bw * 0.5f, 0.0f, bw, h * 0.62f };
}

int PianoKeys::noteAt (juce::Point<float> p, float& velocity) const
{
    const int first = firstNote(), last = first + numOctaves * 12;
    for (const bool black : { true, false })
        for (int n = first; n <= last; ++n)
            if (isBlack (n) == black && keyBounds (n).contains (p))
            {
                velocity = juce::jlimit (0.1f, 1.0f, p.y / keyBounds (n).getHeight());
                return n;
            }
    return -1;
}

void PianoKeys::drawKey (juce::Graphics& g, int n, bool down, float glowLevel) const
{
    const auto& t = theme();
    const auto accent = t.orange;
    const bool black = isBlack (n);
    const float corner = black ? 3.5f : 5.0f;
    const auto k = black ? keyBounds (n).translated (0.0f, down ? 1.0f : 0.0f) : keyBounds (n).reduced (1.0f, 0.0f).translated (0.0f, down ? 1.5f : 0.0f);
    juce::Path shape;
    shape.addRoundedRectangle (k.getX(), k.getY(), k.getWidth(), k.getHeight(), corner, corner, false, false, true, true);
    if (black)
    {
        // Ink on WHITE, black glass on the dark themes; the top's polished face lighter toward the front.
        g.setColour (t.shadow.withAlpha (t.dark ? 0.7f : 0.25f));
        g.fillPath (shape, juce::AffineTransform::translation (1.5f, down ? 1.0f : 3.0f));
        g.setGradientFill (juce::ColourGradient (t.dark ? juce::Colour (0xff0c0d11) : juce::Colour (0xff2d313a), 0.0f, k.getY(),
                                                 t.dark ? juce::Colour (0xff050608) : juce::Colour (0xff17191e), 0.0f, k.getBottom(), false));
        g.fillPath (shape);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (0.0f), 0.0f, k.getY(), juce::Colours::white.withAlpha (t.dark ? 0.1f : 0.16f),
                                                 0.0f, k.getBottom() - 6.0f, false));
        g.fillRoundedRectangle (k.reduced (3.0f, 0.0f).withTrimmedBottom (6.0f), 2.0f);
    }
    else
    {
        // Ceramic on WHITE, graphite on the dark themes.
        g.setColour (t.shadow.withAlpha (t.dark ? 0.6f : 0.12f));
        g.fillPath (shape, juce::AffineTransform::translation (0.0f, down ? 0.5f : 2.0f));
        g.setGradientFill (juce::ColourGradient (t.dark ? t.keyTop.brighter (0.25f) : juce::Colours::white, 0.0f, k.getY(),
                                                 t.dark ? t.keyBottom.brighter (0.15f) : t.keyBottom, 0.0f, k.getBottom(), false));
        g.fillPath (shape);
    }
    if (down)
    {
        // Held: the key sinks and lights from inside (the light stays within it).
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (shape);
        g.setGradientFill (juce::ColourGradient (accent.brighter (0.35f), 0.0f, k.getY(), accent, 0.0f, k.getBottom(), false));
        g.fillRect (k);
        g.setGradientFill (juce::ColourGradient (juce::Colours::white.withAlpha (t.neon ? 0.4f : 0.3f), k.getCentreX(), k.getBottom() - k.getHeight() * 0.3f,
                                                 juce::Colours::white.withAlpha (0.0f), k.getX(), k.getBottom() - k.getHeight() * 0.3f, true));
        g.fillRect (k);
    }
    if (glowLevel > 0.01f)
    {
        // A voice plays this note: a light along the key's front edge, as bright as the voice.
        const juce::Rectangle<float> strip (k.getX() + 5.0f, k.getBottom() - (black ? 9.0f : 11.0f), k.getWidth() - 10.0f, 3.0f);
        const auto c = down ? juce::Colours::white : emissive (accent);
        drawGlow (g, strip.getCentre(), k.getWidth() * 0.5f, c, 0.6f * glowLevel);
        g.setColour (c.withAlpha (juce::jmin (1.0f, 0.3f + glowLevel)));
        g.fillRoundedRectangle (strip, 1.5f);
    }
    if (black)
    {
        if (t.neon && ! down)
        {
            g.setColour (t.violet.withAlpha (0.35f));
            g.strokePath (shape, juce::PathStrokeType (1.0f));
        }
        return;
    }
    g.setColour (down ? accent.darker (0.3f) : t.keyEdge);
    g.strokePath (shape, juce::PathStrokeType (1.0f));
    if (n % 12 == 0)
        drawText (g, noteName (n), { k.getX(), k.getBottom() - 30.0f, k.getWidth(), 12.0f }, Fonts::jost (8.5f, true, 0.06f), down ? onText (accent) : t.caption,
                  juce::Justification::centred);
}

void PianoKeys::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "keyboard");
    const auto& t = theme();
    const auto all = getLocalBounds().toFloat();
    recordShape (all);
    const int first = firstNote(), last = first + numOctaves * 12;

    // Every key at rest, drawn once per range, size and theme.
    bed.draw (g, {}, getWidth(), getHeight(), [&] (juce::Graphics& cg) {
        for (const bool black : { false, true })
            for (int n = first; n <= last; ++n)
                if (isBlack (n) == black)
                    drawKey (cg, n, false, 0.0f);
    });

    // Over it, the keys held or sounding (white first, then every black key a redrawn white one sits under).
    std::array<bool, 128> redrawn {};
    for (int n = first; n <= last; ++n)
    {
        const auto vi = static_cast<size_t> (n);
        if (isBlack (n) || ! (shownHeld[vi] || n == playing || glow[vi] > 0.01f))
            continue;
        drawKey (g, n, shownHeld[vi] || n == playing, glow[vi]);
        redrawn[vi] = true;
    }
    for (int n = first; n <= last; ++n)
    {
        const auto vi = static_cast<size_t> (n);
        if (! isBlack (n))
            continue;
        const bool lit = shownHeld[vi] || n == playing || glow[vi] > 0.01f;
        const bool covered = (n > 0 && redrawn[vi - 1]) || (n < 127 && redrawn[vi + 1]);
        if (lit || covered)
            drawKey (g, n, shownHeld[vi] || n == playing, glow[vi]);
    }
    // The rail the keys go under (once, over everything).
    g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.7f : 0.22f), 0.0f, 0.0f, t.shadow.withAlpha (0.0f), 0.0f, 9.0f, false));
    g.fillRect (all.withHeight (9.0f));
}

void PianoKeys::mouseDown (const juce::MouseEvent& e)
{
    float vel = 0.8f;
    playing = noteAt (e.position, vel);
    if (playing >= 0 && send)
        send (playing, vel, true);
    repaint();
}

void PianoKeys::mouseDrag (const juce::MouseEvent& e)
{
    float vel = 0.8f;
    const int n = noteAt (e.position, vel);
    if (n == playing)
        return;
    if (playing >= 0 && send)
        send (playing, 0.0f, false);
    playing = n;
    if (playing >= 0 && send)
        send (playing, vel, true);
    repaint();
}

void PianoKeys::mouseUp (const juce::MouseEvent&)
{
    if (playing >= 0 && send)
        send (playing, 0.0f, false);
    playing = -1;
    repaint();
}

void PianoKeys::animate (float dt)
{
    // Which notes the voices play, and how loud: each key's front light follows its voice.
    std::array<float, 128> target {};
    for (int v = 0; v < juce::jmin (live.voiceCount, LiveState::maxVoices); ++v)
    {
        const int n = live.voiceNote[static_cast<size_t> (v)];
        if (n >= 0 && n < 128)
            target[static_cast<size_t> (n)] = juce::jmax (target[static_cast<size_t> (n)], std::sqrt (juce::jlimit (0.0f, 1.0f, live.voiceLevel[static_cast<size_t> (v)])));
    }
    const float follow = 1.0f - std::exp (-dt / (reducedMotion ? 0.02f : 0.06f));
    const int first = firstNote(), last = first + numOctaves * 12;
    for (int n = 0; n < 128; ++n)
    {
        const auto vi = static_cast<size_t> (n);
        const float before = glow[vi];
        glow[vi] += (target[vi] - glow[vi]) * follow;
        if (glow[vi] < 0.004f && target[vi] == 0.0f)
            glow[vi] = 0.0f;
        const bool held = live.held[vi];
        const bool moved = std::abs (glow[vi] - before) > 0.004f || (before > 0.0f && glow[vi] == 0.0f);
        if (held != shownHeld[vi] || moved)
        {
            shownHeld[vi] = held;
            if (n >= first && n <= last)
            {
                // Only the key (and its neighbours, which its light and shadow touch) is drawn again.
                const auto k = keyBounds (n).expanded (keyBounds (n).getWidth() * 0.5f, 0.0f);
                repaint (k.getSmallestIntegerContainer());
            }
        }
    }
}

//==============================================================================
// OctaveScreen

OctaveScreen::OctaveScreen (PianoKeys& k) : keys (k)
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("The keyboard's range: the arrows shift it by an octave");
}

void OctaveScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "octave range");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (1.5f);
    recordShape (r);
    drawScreen (g, r, 8.0f);
    const int lo = keys.getLowestOctave();
    drawText (g, "C" + juce::String (lo) + juce::String::fromUTF8 (" \xe2\x80\x93 C") + juce::String (lo + PianoKeys::numOctaves), r.reduced (30.0f, 0.0f),
              Fonts::jost (10.5f, true, 0.1f), t.screenText, juce::Justification::centred);
    const auto colour = emissive (t.orange);
    for (int side = 0; side < 2; ++side)
    {
        const bool canMove = side == 0 ? lo > -1 : lo < 5;
        const float cx = side == 0 ? r.getX() + 15.0f : r.getRight() - 15.0f;
        const float dir = side == 0 ? 1.0f : -1.0f;
        juce::Path chevron;
        chevron.startNewSubPath (cx + 2.5f * dir, r.getCentreY() - 4.5f);
        chevron.lineTo (cx - 2.5f * dir, r.getCentreY());
        chevron.lineTo (cx + 2.5f * dir, r.getCentreY() + 4.5f);
        if (canMove)
            drawGlow (g, { cx, r.getCentreY() }, 9.0f, colour, 0.35f);
        g.setColour (canMove ? colour : t.screenCaption);
        g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    drawScreenGlass (g, r, 8.0f);
}

void OctaveScreen::mouseDown (const juce::MouseEvent& e)
{
    keys.setLowestOctave (keys.getLowestOctave() + (e.position.x < static_cast<float> (getWidth()) * 0.5f ? -1 : 1));
    repaint();
}

} // namespace augur5::spatial
