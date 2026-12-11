#include "Screens.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstring>

namespace augur5::spatial
{

float ladderGain (float hz, float cutoffHz, float k)
{
    const std::complex<float> s (0.0f, hz / cutoffHz);
    const auto p2 = (1.0f + s) * (1.0f + s);
    return (1.0f + k) / std::abs (p2 * p2 + k);
}

namespace
{

juce::String hzText (float hz)
{
    return hz >= 1000.0f ? juce::String (hz / 1000.0f, 2) + " kHz" : juce::String (juce::roundToInt (hz)) + " Hz";
}

float noteHz (int note) { return 440.0f * std::pow (2.0f, (static_cast<float> (note) - 69.0f) / 12.0f); }

// A glowing trace with a soft fill under it (the screens' line style).
void drawTrace (juce::Graphics& g, const juce::Path& line, float floorY, juce::Rectangle<float> area, juce::Colour colour)
{
    juce::Path fill (line);
    const auto b = line.getBounds();
    fill.lineTo (b.getRight(), floorY);
    fill.lineTo (b.getX(), floorY);
    fill.closeSubPath();
    g.setGradientFill (juce::ColourGradient (colour.withAlpha (0.32f), 0.0f, area.getY(), colour.withAlpha (0.0f), 0.0f, floorY, false));
    g.fillPath (fill);
    g.setColour (colour.withAlpha (0.2f));
    g.strokePath (line, juce::PathStrokeType (5.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    g.setColour (colour);
    g.strokePath (line, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

// A stable pseudo-random value in [0, 1) for an integer: grains keep their own jitter and twinkle.
float hash01 (uint32_t x) noexcept
{
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return static_cast<float> (x & 0xffffffU) / 16777216.0f;
}

struct Rgb
{
    float r, g, b;
};

Rgb rgbOf (juce::Colour c) { return { c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue() }; }
Rgb mix (Rgb a, Rgb b, float t) { return { a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t }; }
Rgb scaled (Rgb a, float k) { return { a.r * k, a.g * k, a.b * k }; }
Rgb plus (Rgb a, Rgb b) { return { a.r + b.r, a.g + b.g, a.b + b.b }; }

float smoothstep (float e0, float e1, float x)
{
    const float t = juce::jlimit (0.0f, 1.0f, (x - e0) / (e1 - e0));
    return t * t * (3.0f - 2.0f * t);
}

// Adds one grain of light with a soft round footprint. A grain smaller than a pixel keeps a pixel-wide footprint
// with its energy scaled down, and the footprint's sum is normalised to the continuous one (pi r^2 / 3): a grain
// keeps the same brightness wherever it sits between pixels, so moving grains glide without shimmering.
// The moving light is kept as 16-bit integers, 4096 per unit (up to 16): a third of the memory of floats.
constexpr float lightUnit = 4096.0f;

void splat (std::vector<juce::uint16>& buf, int w, int h, float px, float py, float radius, Rgb c, float intensity,
            std::vector<int>& spanMin, std::vector<int>& spanMax)
{
    const float rad = juce::jmax (radius, 1.1f);
    const float gain = intensity * (radius * radius) / (rad * rad) * lightUnit;
    if (gain < 0.5f)
        return; // under a step of the buffer: nothing to add
    const int x0 = juce::jmax (0, static_cast<int> (std::floor (px - rad))), x1 = juce::jmin (w - 1, static_cast<int> (std::ceil (px + rad)));
    const int y0 = juce::jmax (0, static_cast<int> (std::floor (py - rad))), y1 = juce::jmin (h - 1, static_cast<int> (std::ceil (py + rad)));
    if (x0 > x1 || y0 > y1)
        return;
    const float inv = 1.0f / (rad * rad);
    float sum = 0.0f; // over the whole footprint, edges of the image included
    for (int y = static_cast<int> (std::floor (py - rad)); y <= static_cast<int> (std::ceil (py + rad)); ++y)
    {
        const float dy = static_cast<float> (y) + 0.5f - py;
        for (int x = static_cast<int> (std::floor (px - rad)); x <= static_cast<int> (std::ceil (px + rad)); ++x)
        {
            const float dx = static_cast<float> (x) + 0.5f - px;
            const float d2 = (dx * dx + dy * dy) * inv;
            if (d2 < 1.0f)
                sum += (1.0f - d2) * (1.0f - d2);
        }
    }
    if (sum <= 0.0f)
        return;
    const float norm = juce::MathConstants<float>::pi * rad * rad / 3.0f / sum;
    juce::uint16* const data = buf.data(); // a local pointer: MSVC would reload the vector's after every store
    const float kr = c.r * gain * norm, kg = c.g * gain * norm, kb = c.b * gain * norm;
    for (int y = y0; y <= y1; ++y)
    {
        auto& lo = spanMin[static_cast<size_t> (y)];
        auto& hi = spanMax[static_cast<size_t> (y)];
        lo = juce::jmin (lo, x0);
        hi = juce::jmax (hi, x1);
        const float dy = static_cast<float> (y) + 0.5f - py;
        for (int x = x0; x <= x1; ++x)
        {
            const float dx = static_cast<float> (x) + 0.5f - px;
            const float d2 = (dx * dx + dy * dy) * inv;
            if (d2 >= 1.0f)
                continue;
            float k = 1.0f - d2;
            k *= k;
            auto* p = data + (y * w + x) * 3;
            p[0] = static_cast<juce::uint16> (juce::jmin (65535, p[0] + static_cast<int> (kr * k + 0.5f)));
            p[1] = static_cast<juce::uint16> (juce::jmin (65535, p[1] + static_cast<int> (kg * k + 0.5f)));
            p[2] = static_cast<juce::uint16> (juce::jmin (65535, p[2] + static_cast<int> (kb * k + 0.5f)));
        }
    }
}

// Light that runs past full eases toward white instead of clipping flat; a table indexed by value * 1024 (0..4).
const std::array<juce::uint8, 4096>& toneTable()
{
    static const auto table = [] {
        std::array<juce::uint8, 4096> t {};
        for (size_t i = 0; i < t.size(); ++i)
        {
            const float v = static_cast<float> (i) / 1024.0f;
            const float shaped = v < 0.85f ? v : 0.85f + 0.15f * (1.0f - std::exp (-(v - 0.85f) / 0.15f));
            t[i] = static_cast<juce::uint8> (juce::jlimit (0.0f, 255.0f, shaped * 255.0f + 0.5f));
        }
        return t;
    }();
    return table;
}

// The value a tone byte stands for (the inverse of the table), to add light to an already-toned pixel.
const std::array<float, 256>& inverseTone()
{
    static const auto table = [] {
        std::array<float, 256> t {};
        for (size_t b = 0; b < t.size(); ++b)
        {
            const float shaped = static_cast<float> (b) / 255.0f;
            t[b] = shaped < 0.85f ? shaped : juce::jmin (3.9f, 0.85f - 0.15f * std::log (juce::jmax (1.0e-4f, 1.0f - (shaped - 0.85f) / 0.15f)));
        }
        return t;
    }();
    return table;
}

// One pixel of light into bytes: past full, the excess spills into all three channels (hot spots go white).
void toBytes (float rr, float gg, float bb, juce::uint8* out, const std::array<juce::uint8, 4096>& tone) noexcept
{
    const float top = juce::jmax (rr, gg, bb);
    if (top > 1.0f)
    {
        const float spill = (top - 1.0f) * 0.35f;
        rr += spill;
        gg += spill;
        bb += spill;
    }
    out[0] = tone[static_cast<size_t> (juce::jlimit (0.0f, 3.999f, rr) * 1024.0f)];
    out[1] = tone[static_cast<size_t> (juce::jlimit (0.0f, 3.999f, gg) * 1024.0f)];
    out[2] = tone[static_cast<size_t> (juce::jlimit (0.0f, 3.999f, bb) * 1024.0f)];
}

// Day: colours straight into bytes (no tone curve: a pale sky must stay pale).
void toBytesLinear (Rgb c, juce::uint8* out) noexcept
{
    out[0] = static_cast<juce::uint8> (juce::jlimit (0.0f, 255.0f, c.r * 255.0f + 0.5f));
    out[1] = static_cast<juce::uint8> (juce::jlimit (0.0f, 255.0f, c.g * 255.0f + 0.5f));
    out[2] = static_cast<juce::uint8> (juce::jlimit (0.0f, 255.0f, c.b * 255.0f + 0.5f));
}

// Day: a grain is ink, not light. It is stored as absorbance (-ln of the colour it leaves on white), so grains that
// overlap deepen like ink does; the final pass multiplies the ground by exp (-absorbance).
Rgb absorbanceOf (Rgb ink) noexcept
{
    return { -std::log (juce::jmax (0.03f, ink.r)), -std::log (juce::jmax (0.03f, ink.g)), -std::log (juce::jmax (0.03f, ink.b)) };
}

// exp (-a) for a in [0, 16), by a * 256: indexed by the 16-bit buffer value >> 4.
const std::array<float, 4096>& transmittance()
{
    static const auto table = [] {
        std::array<float, 4096> t {};
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = std::exp (-static_cast<float> (i) / 256.0f);
        return t;
    }();
    return table;
}

// A sine from a table: the sea evaluates five waves for every grain, every frame.
float fastSin (float x) noexcept
{
    static const auto table = [] {
        std::array<float, 4097> t {};
        for (size_t i = 0; i < t.size(); ++i)
            t[i] = std::sin (juce::MathConstants<float>::twoPi * static_cast<float> (i) / 4096.0f);
        return t;
    }();
    float u = x * (1.0f / juce::MathConstants<float>::twoPi);
    u -= std::floor (u);
    const float f = u * 4096.0f;
    const int i = juce::jmin (4095, static_cast<int> (f));
    const float r = f - static_cast<float> (i);
    return table[static_cast<size_t> (i)] + (table[static_cast<size_t> (i + 1)] - table[static_cast<size_t> (i)]) * r;
}

// The swell: five waves, long and slow to short and quick, mostly rolling toward the listener. Deep water: a wave
// of number k runs at omega = sqrt (g k), so the long ones travel fastest.
struct SeaWave
{
    float k, omega, dirX, dirD, amp, phase;
};

const std::array<SeaWave, 5>& seaWaves()
{
    static const auto waves = [] {
        constexpr float g = 1.05f; // world units: a 1.5-unit wave takes about 3 s
        const float lambda[5] { 2.4f, 1.3f, 0.8f, 0.45f, 0.27f };
        const float amp[5] { 0.05f, 0.03f, 0.018f, 0.009f, 0.005f };
        const float angle[5] { 0.0f, 0.35f, -0.5f, 0.9f, -1.1f };
        const float phase[5] { 0.0f, 1.7f, 4.1f, 2.3f, 5.5f };
        std::array<SeaWave, 5> w {};
        for (size_t j = 0; j < w.size(); ++j)
        {
            const float k = juce::MathConstants<float>::twoPi / lambda[j];
            w[j] = { k, std::sqrt (g * k), std::sin (angle[j]), -std::cos (angle[j]), amp[j], phase[j] }; // -D: toward the eye
        }
        return w;
    }();
    return waves;
}
} // namespace

//==============================================================================
// GrainLayer

void GrainLayer::prepare (int width, int height)
{
    if (width == w && height == h)
        return;
    w = juce::jmax (1, width);
    h = juce::jmax (1, height);
    light.assign (static_cast<size_t> (w * h * 3), 0);
    spanMin.assign (static_cast<size_t> (h), w);
    spanMax.assign (static_cast<size_t> (h), -1);
    image = juce::Image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
}

void GrainLayer::add (float px, float py, float radius, float r, float g, float b, float intensity)
{
    splat (light, w, h, px, py, radius, { r, g, b }, intensity, spanMin, spanMax);
}

const juce::Image& GrainLayer::render()
{
    image.clear (image.getBounds());
    juce::Image::BitmapData bd (image, juce::Image::BitmapData::writeOnly);
    juce::uint16* const data = light.data();
    const auto& tone = toneTable();
    constexpr float perUnit = 1.0f / lightUnit;
    for (int y = 0; y < h; ++y)
    {
        const int lo = juce::jmax (0, spanMin[static_cast<size_t> (y)]), hi = juce::jmin (w - 1, spanMax[static_cast<size_t> (y)]);
        spanMin[static_cast<size_t> (y)] = w;
        spanMax[static_cast<size_t> (y)] = -1;
        juce::uint8* const line = bd.getLinePointer (y);
        for (int x = lo; x <= hi; ++x)
        {
            juce::uint16* const m = data + (y * w + x) * 3;
            if ((m[0] | m[1] | m[2]) == 0)
                continue;
            juce::uint8 rgb[3];
            toBytes (static_cast<float> (m[0]) * perUnit, static_cast<float> (m[1]) * perUnit, static_cast<float> (m[2]) * perUnit, rgb, tone);
            m[0] = m[1] = m[2] = 0;
            const auto alpha = juce::jmax (rgb[0], rgb[1], rgb[2]); // premultiplied: the colour never exceeds its alpha
            reinterpret_cast<juce::PixelARGB*> (line + x * bd.pixelStride)->setARGB (alpha, rgb[0], rgb[1], rgb[2]);
        }
    }
    return image;
}

//==============================================================================
// FilterScreen

float FilterShape::gain (float hz) const
{
    // The ladder family's 24 dB low-pass is the 4-pole loop; every other shape (12 dB, band- and high-pass, the
    // multimode's and BITE's 2-pole) is drawn as its state-variable response, squared for 24 dB. Then the high-pass.
    const float fc = juce::jmax (20.0f, cutoff);
    const bool bite = model == 4;
    const bool twelve = bite || slope == 1;
    const int m = bite && mode == 1 ? 0 : mode; // BITE has no band-pass: it uses its low-pass
    float g = 1.0f;
    if (! twelve && m == 0)
        g = ladderGain (hz, fc, juce::jlimit (0.0f, 3.8f, reso * 3.8f));
    else
    {
        const std::complex<float> s (0.0f, hz / fc);
        const float q = 0.55f + 9.0f * reso * reso;
        const auto den = s * s + s / q + 1.0f;
        auto h = m == 0 ? 1.0f / den : (m == 1 ? (s / q) / den : (s * s) / den);
        if (! twelve)
            h = h * h;
        g = std::abs (h);
    }
    if (hpf > 10.5f)
    {
        const std::complex<float> sh (0.0f, hz / hpf);
        g *= std::abs ((sh * sh) / (sh * sh + 1.414f * sh + 1.0f));
    }
    return g;
}

FilterScreen::FilterScreen (APVTS& state, const LiveState& l)
    : cutoff (state, "flt_cutoff"), reso (state, "flt_reso"), model (state, "flt_model"), slope (state, "flt_slope"), mode (state, "flt_mode"),
      hpf (state, "hpf_cutoff"), live (l)
{
    setInterceptsMouseClicks (false, false);
    shown = read();
}

FilterShape FilterScreen::read() const
{
    FilterShape f;
    f.cutoff = juce::jlimit (20.0f, 20000.0f, cutoff.value());
    f.reso = reso.value();
    f.hpf = hpf.value();
    f.model = model.index();
    f.slope = slope.index();
    f.mode = mode.index();
    return f;
}

void FilterScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "filter screen");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    drawScreen (g, r, 8.0f);
    const auto colour = emissive (t.orange);
    const float x0 = r.getX() + 6.0f, x1 = r.getRight() - 6.0f, yTop = r.getY() + 7.0f, yBot = r.getBottom() - 14.0f;
    const auto xOf = [&] (float hz) { return x0 + (x1 - x0) * std::log (hz / 20.0f) / std::log (1000.0f); };
    const auto yOf = [&] (float db) { return juce::jmap (juce::jlimit (-42.0f, 18.0f, db), 18.0f, -42.0f, yTop, yBot); };
    for (float hz : { 100.0f, 1000.0f, 10000.0f })
    {
        g.setColour (t.screenGrid);
        g.fillRect (xOf (hz), yTop, 1.0f, yBot - yTop);
        drawText (g, hz >= 10000.0f ? "10k" : (hz >= 1000.0f ? "1k" : "100"), { xOf (hz) - 15.0f, yBot + 1.0f, 30.0f, 11.0f }, Fonts::mono (7.0f),
                  t.screenCaption, juce::Justification::centred);
    }
    g.setColour (t.screenGrid);
    g.fillRect (x0, yOf (0.0f), x1 - x0, 1.0f);

    // The harmonics of every sounding voice's note (a saw: the h-th at 1/h). Each is a column of grains rising from
    // the floor to the level the filter lets through, capped by a bright grain, white-hot where the resonance lifts
    // it; a faint grain marks where it stood before the filter.
    if (! recording)
    {
        const auto inner = r.reduced (1.0f);
        const float scale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
        grains.prepare (juce::roundToInt (inner.getWidth() * scale), juce::roundToInt (inner.getHeight() * scale));
        const auto put = [&] (float x, float y, float radius, juce::Colour c, float intensity) {
            grains.add ((x - inner.getX()) * scale, (y - inner.getY()) * scale, radius * scale, c.getFloatRed(), c.getFloatGreen(), c.getFloatBlue(), intensity);
        };
        const auto hot = juce::Colour (0xffffebcc);
        const auto ghost = t.screenCaption;
        const int count = juce::jlimit (0, LiveState::maxVoices, live.voiceCount);
        for (size_t v = 0; v < static_cast<size_t> (count); ++v)
        {
            const float voice = juce::jmin (1.0f, live.voiceLevel[v]);
            if (voice < 0.004f || live.voiceNote[v] < 0)
                continue;
            const float f0 = noteHz (live.voiceNote[v]);
            for (int harmonic = 1; harmonic <= 40; ++harmonic)
            {
                const float hz = f0 * static_cast<float> (harmonic);
                if (hz > 20000.0f)
                    break;
                if (hz < 20.0f)
                    continue;
                const float before = voice / static_cast<float> (harmonic);
                const float after = before * shown.gain (hz);
                const float x = xOf (hz);
                const float yBefore = yOf (20.0f * std::log10 (before));
                const float yAfter = yOf (20.0f * std::log10 (juce::jmax (1.0e-5f, after)));
                put (x, yBefore, 0.9f, ghost, 0.7f * voice);
                const float height = yBot - yAfter;
                if (height < 1.0f)
                    continue;
                // Evenly spaced grains, all rising at one speed: a taller column only shows more of them.
                constexpr float spacing = 4.5f, speed = 9.0f; // pixels, pixels per second
                const float offset = std::fmod (clock * speed, spacing);
                for (float pos = offset; pos < height; pos += spacing)
                {
                    const float rise = pos / height;
                    const float edge = juce::jlimit (0.0f, 1.0f, (height - pos) * 0.5f); // the top grain fades in, never pops
                    put (x, yBot - pos, 0.9f, colour.interpolatedWith (hot, rise * rise), (0.55f + 1.1f * rise) * edge);
                }
                const float octavesAway = std::log2 (hz / shown.cutoff);
                const float ringing = std::exp (-octavesAway * octavesAway * 12.0f) * shown.reso;
                put (x, yAfter, 1.15f + 0.9f * ringing, colour.interpolatedWith (hot, 0.4f + 0.6f * ringing), 1.7f + 2.2f * ringing);
            }
        }
        g.setOpacity (1.0f); // drawImage takes the current colour's opacity (the faint grid colour, here)
        g.drawImage (grains.render(), inner, juce::RectanglePlacement::stretchToFit);
    }

    juce::Path curve;
    for (float x = x0; x <= x1; x += 2.0f)
    {
        const float hz = 20.0f * std::pow (1000.0f, (x - x0) / (x1 - x0));
        const float y = yOf (20.0f * std::log10 (juce::jmax (1.0e-5f, shown.gain (hz))));
        if (x == x0)
            curve.startNewSubPath (x, y);
        else
            curve.lineTo (x, y);
    }
    {
        juce::Graphics::ScopedSaveState s (g);
        g.reduceClipRegion (r.reduced (1.0f).toNearestInt());
        drawTrace (g, curve, yBot, r, colour);
        const float xc = juce::jlimit (x0, x1, xOf (shown.cutoff));
        g.setColour (colour.withAlpha (0.28f));
        g.fillRect (xc, yTop, 1.0f, yBot - yTop);
        const float yc = yOf (20.0f * std::log10 (juce::jmax (1.0e-5f, shown.gain (shown.cutoff))));
        drawGlow (g, { xc, yc }, 10.0f, colour, 0.9f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (xc - 2.0f, yc - 2.0f, 4.0f, 4.0f);
        const bool left = xc > x1 - 70.0f;
        drawText (g, hzText (shown.cutoff), { left ? xc - 64.0f : xc + 6.0f, yTop, 58.0f, 11.0f }, Fonts::mono (7.5f), t.screenText,
                  left ? juce::Justification::centredRight : juce::Justification::centredLeft);
    }
    drawScreenGlass (g, r, 8.0f);
}

void FilterScreen::animate (float dt)
{
    clock += reducedMotion ? dt * 0.3f : dt;
    const auto now = read();
    bool sounding = false;
    for (int v = 0; v < juce::jmin (live.voiceCount, LiveState::maxVoices); ++v)
        sounding = sounding || (live.voiceLevel[static_cast<size_t> (v)] >= 0.004f && live.voiceNote[static_cast<size_t> (v)] >= 0);
    if (now == shown && ! sounding && ! wasSounding)
        return;
    wasSounding = sounding; // one more frame after the sound stops, to clear the grains
    shown = now;
    repaint();
}

//==============================================================================
// EnvelopeScreen

EnvelopeScreen::EnvelopeScreen (APVTS& state, const std::array<juce::String, 4>& ids, juce::Colour a, const juce::String& n, const LiveState& l)
    : adsr { ParamLink (state, ids[0]), ParamLink (state, ids[1]), ParamLink (state, ids[2]), ParamLink (state, ids[3]) }, role (Accent::of (a)),
      name (n), live (l)
{
    setInterceptsMouseClicks (false, false);
    seenNoteOns = live.noteOns;
}

void EnvelopeScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "envelope " + name);
    const auto accent = role.get();
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    drawScreen (g, r, 8.0f);
    const auto colour = emissive (accent);
    const float x0 = r.getX() + 9.0f, x1 = r.getRight() - 9.0f, top = r.getY() + 10.0f, base = r.getBottom() - 9.0f;
    for (int i = 1; i < 4; ++i)
    {
        g.setColour (t.screenGrid);
        g.fillRect (x0, top + (base - top) * static_cast<float> (i) / 4.0f, x1 - x0, 1.0f);
    }
    const float wa = 0.06f + 0.30f * shownShape[0], wd = 0.06f + 0.30f * shownShape[1], ws = 0.22f, wr = 0.06f + 0.34f * shownShape[3];
    const float W = (x1 - x0) / (wa + wd + ws + wr);
    const float xa = x0 + wa * W, xd = xa + wd * W, xs = xd + ws * W, xr = x1;
    const float sY = base - shownShape[2] * (base - top);
    juce::Path p;
    p.startNewSubPath (x0, base);
    p.quadraticTo (x0 + (xa - x0) * 0.12f, top, xa, top);
    p.quadraticTo (xa + (xd - xa) * 0.18f, sY, xd, sY);
    p.lineTo (xs, sY);
    p.quadraticTo (xs + (xr - xs) * 0.18f, base, xr, base);
    drawTrace (g, p, base, r, colour);
    for (auto pt : { juce::Point<float> (xa, top), juce::Point<float> (xd, sY), juce::Point<float> (xs, sY) })
    {
        g.setColour (t.screenBottom);
        g.fillEllipse (pt.x - 3.0f, pt.y - 3.0f, 6.0f, 6.0f);
        g.setColour (colour);
        g.drawEllipse (pt.x - 3.0f, pt.y - 3.0f, 6.0f, 6.0f, 1.3f);
    }
    // Where the note is, riding the shape.
    if (shownStage > 0)
    {
        const float f = juce::jlimit (0.0f, 1.0f, shownFrac);
        const float x = shownStage == 1 ? x0 + (xa - x0) * f : shownStage == 2 ? xa + (xd - xa) * f : shownStage == 3 ? xd + (xs - xd) * f : xs + (xr - xs) * f;
        const float y = base - juce::jlimit (0.0f, 1.0f, shownLevel) * (base - top);
        g.setColour (colour.withAlpha (0.22f));
        g.fillRect (x, top, 1.0f, base - top);
        drawGlow (g, { x, y }, 13.0f, colour, 0.95f);
        g.setColour (colour);
        g.fillEllipse (x - 3.0f, y - 3.0f, 6.0f, 6.0f);
        g.setColour (juce::Colours::white);
        g.fillEllipse (x - 1.3f, y - 1.3f, 2.6f, 2.6f);
    }
    drawScreenGlass (g, r, 8.0f);
}

void EnvelopeScreen::animate (float dt)
{
    // The follower: the same RC shapes as the engine (decay and release are -60 dB times), started by each key press.
    const float a = juce::jmax (0.001f, adsr[0].value()), d = juce::jmax (0.001f, adsr[1].value());
    const float s = juce::jlimit (0.0f, 1.0f, adsr[2].value()), rel = juce::jmax (0.001f, adsr[3].value());
    if (live.noteOns != seenNoteOns)
    {
        seenNoteOns = live.noteOns;
        stage = 1;
        time = 0.0f;
        releaseFrom = level; // the attack starts where the envelope is
    }
    else if (! live.gate && stage >= 1 && stage <= 3)
    {
        stage = 4;
        time = 0.0f;
        releaseFrom = level;
    }
    time += dt;
    switch (stage)
    {
        case 1:
            frac = time / a;
            if (frac < 1.0f)
            {
                level = releaseFrom + (1.0f - releaseFrom) * (1.0f - std::exp (-3.0f * frac)) / (1.0f - std::exp (-3.0f));
                break;
            }
            stage = 2;
            time -= a;
            [[fallthrough]];
        case 2:
            frac = time / d;
            if (frac < 1.0f)
            {
                level = s + (1.0f - s) * std::exp (-6.9f * frac);
                break;
            }
            stage = 3;
            time -= d;
            [[fallthrough]];
        case 3:
            frac = juce::jmin (1.0f, time / 1.5f); // the dot crosses the plateau, then waits at its end
            level = s;
            break;
        case 4:
            frac = time / rel;
            level = releaseFrom * std::exp (-6.9f * frac);
            if (frac >= 1.0f)
            {
                stage = 0;
                level = 0.0f;
            }
            break;
        default: break;
    }

    const std::array<float, 4> shape { adsr[0].normalised(), adsr[1].normalised(), adsr[2].normalised(), adsr[3].normalised() };
    if (shape == shownShape && stage == shownStage && std::abs (frac - shownFrac) < 0.002f && std::abs (level - shownLevel) < 0.002f)
        return;
    shownShape = shape;
    shownStage = stage;
    shownFrac = frac;
    shownLevel = level;
    repaint();
}

//==============================================================================
// VoiceMeters

VoiceMeters::VoiceMeters (const LiveState& l) : live (l)
{
    setInterceptsMouseClicks (false, false);
    shownNote.fill (-1);
}

void VoiceMeters::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "voice meters");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    drawScreen (g, r, 8.0f);
    drawText (g, "VOICE ACTIVITY", { r.getX() + 12.0f, r.getY() + 6.0f, 150.0f, 12.0f }, Fonts::jost (8.5f, true, 0.24f), t.screenCaption,
              juce::Justification::centredLeft);
    const auto colour = emissive (t.orange);
    constexpr int segs = 6;
    const int n = juce::jlimit (1, LiveState::maxVoices, shownCount);
    const float left = r.getX() + 20.0f, right = r.getRight() - 20.0f;
    const float pitch = (right - left) / static_cast<float> (n);
    const float segW = juce::jmin (24.0f, pitch * 0.62f);
    const float meterTop = r.getY() + 22.0f, meterBottom = r.getBottom() - 16.0f;
    const float segH = (meterBottom - meterTop - 1.5f * (segs - 1)) / static_cast<float> (segs);
    const bool names = n <= 8; // the note a voice plays, where there is room for it
    for (int i = 0; i < n; ++i)
    {
        const auto vi = static_cast<size_t> (i);
        const float cx = left + pitch * (static_cast<float> (i) + 0.5f);
        for (int j = 0; j < segs; ++j)
        {
            const float lit = juce::jlimit (0.0f, 1.0f, shown[vi] * segs - static_cast<float> (j));
            const juce::Rectangle<float> seg (cx - segW * 0.5f, meterBottom - static_cast<float> (j + 1) * segH - static_cast<float> (j) * 1.5f, segW, segH);
            if (lit > 0.02f)
                drawGlow (g, seg.getCentre(), 14.0f, colour, 0.35f * lit);
            g.setColour (juce::Colours::white.withAlpha (0.07f).interpolatedWith (colour, lit));
            g.fillRoundedRectangle (seg, 1.2f);
        }
        const bool playing = names && shownNote[vi] >= 0 && shown[vi] > 0.004f;
        const auto label = playing ? juce::MidiMessage::getMidiNoteName (shownNote[vi], true, true, 3) : juce::String (i + 1);
        drawText (g, label, { cx - pitch * 0.5f + 1.0f, r.getBottom() - 14.0f, pitch - 2.0f, 11.0f }, Fonts::mono (7.5f),
                  playing ? t.screenText : t.screenCaption, juce::Justification::centred);
    }
    drawScreenGlass (g, r, 8.0f);
}

void VoiceMeters::animate (float)
{
    bool changed = live.voiceCount != shownCount;
    shownCount = live.voiceCount;
    for (size_t i = 0; i < static_cast<size_t> (LiveState::maxVoices); ++i)
    {
        const float v = juce::jlimit (0.0f, 1.0f, live.voiceLevel[i]);
        if (std::abs (v - shown[i]) > 0.005f || live.voiceNote[i] != shownNote[i])
        {
            shown[i] = v;
            shownNote[i] = live.voiceNote[i];
            changed = true;
        }
    }
    if (changed)
        repaint();
}

//==============================================================================
// PresetScreen

PresetScreen::PresetScreen (augur5::PresetManager& p, std::function<void()> open) : presets (p), openMenu (std::move (open))
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setTooltip ("Sounds: the name opens the list, the arrows step through it");
    shownName = presets.getCurrentName();
}

void PresetScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "preset");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (1.5f);
    recordShape (r);
    drawScreen (g, r, 10.0f);
    drawText (g, shownName, r.reduced (42.0f, 0.0f), Fonts::jost (14.0f, false, 0.04f), t.screenText, juce::Justification::centred);
    const auto colour = emissive (t.orange);
    for (int side = 0; side < 2; ++side)
    {
        const float cx = side == 0 ? r.getX() + 20.0f : r.getRight() - 20.0f;
        juce::Path chevron;
        const float dir = side == 0 ? 1.0f : -1.0f;
        chevron.startNewSubPath (cx + 2.5f * dir, r.getCentreY() - 5.0f);
        chevron.lineTo (cx - 2.5f * dir, r.getCentreY());
        chevron.lineTo (cx + 2.5f * dir, r.getCentreY() + 5.0f);
        drawGlow (g, { cx, r.getCentreY() }, 10.0f, colour, 0.35f);
        g.setColour (colour);
        g.strokePath (chevron, juce::PathStrokeType (1.6f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    drawScreenGlass (g, r, 10.0f);
}

void PresetScreen::mouseDown (const juce::MouseEvent& e)
{
    if (e.position.x < 44.0f)
        presets.previous();
    else if (e.position.x > static_cast<float> (getWidth()) - 44.0f)
        presets.next();
    else if (openMenu)
        openMenu();
}

void PresetScreen::animate (float)
{
    const auto name = presets.getCurrentName();
    if (name != shownName)
    {
        shownName = name;
        repaint();
    }
}

//==============================================================================
// HorizonScreen

HorizonScreen::HorizonScreen (augur5::AudioTap& t, std::function<double()> sr)
    : juce::Thread ("AUGUR-5 horizon"), tap (t), sampleRate (std::move (sr))
{
    setInterceptsMouseClicks (false, false);
    setOpaque (false);
    for (size_t k = 0; k < static_cast<size_t> (layers); ++k)
        for (size_t b = 0; b < static_cast<size_t> (bins); ++b)
            history[k][b] = 0.1f + 0.06f * std::sin (static_cast<float> (b) * 0.21f + static_cast<float> (k) * 0.7f);
}

HorizonScreen::~HorizonScreen()
{
    signalThreadShouldExit();
    wake.signal();
    stopThread (4000);
    cancelPendingUpdate();
}

void HorizonScreen::analyse (float dt)
{
    Row target {};
    if (useTest)
        target = testSpectrum;
    else
    {
        // Everything the audio thread pushed since the last frame (a fast host can push more than one pull holds).
        int total = 0;
        for (int got = tap.pull (pullBuffer.data(), static_cast<int> (pullBuffer.size())); got > 0;
             got = tap.pull (pullBuffer.data(), static_cast<int> (pullBuffer.size())))
        {
            total += got;
            for (int i = 0; i < got; ++i)
            {
                ring[static_cast<size_t> (ringPos)] = pullBuffer[static_cast<size_t> (i)];
                ringPos = (ringPos + 1) % fftSize;
            }
        }
        if (total > 0)
        {
            for (int i = 0; i < fftSize; ++i)
                fftData[static_cast<size_t> (i)] = ring[static_cast<size_t> ((ringPos + i) % fftSize)];
            std::fill (fftData.begin() + fftSize, fftData.end(), 0.0f);
            window.multiplyWithWindowingTable (fftData.data(), static_cast<size_t> (fftSize));
            fft.performFrequencyOnlyForwardTransform (fftData.data(), true);
            const double sr = sampleRate ? sampleRate() : 48000.0;
            const float binHz = static_cast<float> (sr > 0.0 ? sr : 48000.0) / static_cast<float> (fftSize);
            constexpr float fLo = 30.0f, fHi = 16000.0f;
            for (int i = 0; i < bins; ++i)
            {
                const float u0 = static_cast<float> (i) / bins, u1 = static_cast<float> (i + 1) / bins;
                const int b0 = juce::jlimit (1, fftSize / 2 - 1, static_cast<int> (fLo * std::pow (fHi / fLo, u0) / binHz));
                const int b1 = juce::jlimit (b0 + 1, fftSize / 2, static_cast<int> (fLo * std::pow (fHi / fLo, u1) / binHz));
                float peak = 0.0f;
                for (int b = b0; b < b1; ++b)
                    peak = juce::jmax (peak, fftData[static_cast<size_t> (b)]);
                const float db = juce::Decibels::gainToDecibels (peak / static_cast<float> (fftSize / 4), -100.0f);
                target[static_cast<size_t> (i)] = juce::jlimit (0.0f, 1.0f, juce::jmap (db, -72.0f, 0.0f, 0.0f, 1.0f));
            }
            const auto copy = target;
            for (size_t i = 1; i + 1 < static_cast<size_t> (bins); ++i)
                target[i] = juce::jmax (copy[i], 0.25f * copy[i - 1] + 0.5f * copy[i] + 0.25f * copy[i + 1]);
            // Contrast: a note's fundamental and strong partials stand out of the broad body of its spectrum (a
            // sawtooth fills every band above its note), so the sea rises where the notes are.
            for (auto& v : target)
                v = v * v * (1.6f - 0.6f * v);
        }
    }
    // Meter ballistics: up at once, down at 1.4 per second.
    for (size_t b = 0; b < static_cast<size_t> (bins); ++b)
    {
        auto& s = spectrum[b];
        s = target[b] > s ? target[b] : juce::jmax (target[b], s - dt * 1.4f);
    }
}

void HorizonScreen::animate (float dt)
{
    clockNow += dt;
    analyse (dt);
    float sum = 0.0f;
    for (auto v : spectrum)
        sum += v;
    levelNow += (sum / bins - levelNow) * juce::jmin (1.0f, dt * 6.0f);
    // Reduced motion: the land rolls in slowly and the grains hold still (gentler, not frozen).
    const float period = rowPeriod (reducedMotion);
    acc += dt;
    while (acc >= period)
    {
        acc -= period;
        head = (head + 1) % layers;
        auto& row = history[static_cast<size_t> (head)];
        for (size_t b = 0; b < static_cast<size_t> (bins); ++b)
        {
            // The quiet landscape stays under the sound.
            const float hills = 0.08f + 0.05f * std::sin (static_cast<float> (b) * 0.21f + clockNow * 0.35f);
            row[b] = juce::jmax (hills, spectrum[b]);
        }
    }
    if (! isShowing())
        return; // tools draw it themselves, on their own thread
    // After 2 s of silence: 15 frames a second instead of 30 (the land still rolls at the same speed, in larger
    // steps). The first sound brings 30 back on the next frame.
    quietFor = *std::max_element (spectrum.begin(), spectrum.end()) > 0.02f ? 0.0f : quietFor + dt;
    skipFrame = quietFor > 2.0f && ! skipFrame;
    if (skipFrame)
        return;
    if (! isThreadRunning())
        startThread (juce::Thread::Priority::low);
    {
        const juce::ScopedLock sl (jobLock);
        pending = makeJob (juce::jmax (1.0f, paintScale));
        hasPending = true;
    }
    wake.signal();
}

HorizonScreen::Job HorizonScreen::makeJob (float scale) const
{
    Job job;
    job.history = history;
    job.head = head;
    job.clock = clockNow;
    job.acc = acc;
    job.level = levelNow;
    job.theme = theme();
    job.reducedMotion = reducedMotion;
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    job.width = r.getWidth();
    job.height = r.getHeight();
    job.scale = juce::jlimit (1.0f, 3.0f, scale);
    return job;
}

void HorizonScreen::run()
{
    while (! threadShouldExit())
    {
        wake.wait (250);
        if (threadShouldExit())
            break;
        Job job;
        {
            const juce::ScopedLock sl (jobLock);
            if (! hasPending)
                continue;
            job = pending;
            hasPending = false;
        }
        renderField (job, back);
        {
            const juce::ScopedLock sl (imageLock);
            std::swap (front, back);
        }
        triggerAsyncUpdate();
    }
}

void HorizonScreen::renderField (const Job& job, juce::Image& target)
{
    const auto& t = job.theme;
    const bool neon = t.neon, day = ! t.dark; // day: grains as ink on a light field
    const float W = job.width, H = job.height;
    const int w = juce::jmax (1, juce::roundToInt (W * job.scale)), h = juce::jmax (1, juce::roundToInt (H * job.scale));
    const float s = static_cast<float> (w) / W;
    const float horizonY = H * 0.45f, floorY = H - 18.0f, cx = W * 0.5f;
    const Rgb orange = rgbOf (emissive (t.orange)), cobalt = rgbOf (emissive (t.cobalt)), violet = rgbOf (emissive (t.violet));
    const Rgb hot = neon ? Rgb { 1.0f, 0.86f, 0.96f } : Rgb { 1.0f, 0.92f, 0.8f };
    const Rgb starlight = neon ? Rgb { 0.86f, 0.8f, 1.0f } : Rgb { 0.78f, 0.86f, 1.0f };
    const float sunR = H * (neon ? 0.27f : 0.2f); // NEON: a larger sun, mostly above the horizon
    constexpr float camH = 0.5f;                 // eye height over the water (world units)
    const float fy = (floorY - horizonY) / camH; // screen pixels per unit of height / distance
    const bool still = job.reducedMotion;

    if (! target.isValid() || target.getWidth() != w || target.getHeight() != h)
        target = juce::Image (juce::Image::ARGB, w, h, false, juce::SoftwareImageType()); // ARGB: drawn without a conversion

    // Everything that does not move is baked once per size and theme: the sky and ground, the warm band, the line
    // of light at the horizon, the sun's glow, NEON's grid, the screen's inner shade and its glass. What the level
    // brightens is baked too, as a shape the level scales in the final pass.
    if (w != field.w || h != field.h || t.id != field.themeId)
    {
        field.w = w;
        field.h = h;
        field.themeId = t.id;
        const auto n = static_cast<size_t> (w * h);
        field.light.assign (n * 3, 0);
        field.still0.assign (n * 4, 0);
        field.still1.assign (n * 4, 0);
        field.spanMin.assign (static_cast<size_t> (h), w);
        field.spanMax.assign (static_cast<size_t> (h), -1);
        field.litMin.assign (static_cast<size_t> (h), w);
        field.litMax.assign (static_cast<size_t> (h), -1);
        // Night.
        const Rgb skyTop = rgbOf (juce::Colour (0xff04070e)), skyLow = rgbOf (juce::Colour (0xff17213b));
        const Rgb groundTop = rgbOf (juce::Colour (0xff0b1020)), groundLow = rgbOf (juce::Colour (0xff04060a));
        // NEON: a violet night burning magenta at the horizon, over a black plane.
        const Rgb neonTop { 0.025f, 0.008f, 0.07f }, neonMid { 0.12f, 0.022f, 0.21f }, neonLow { 0.5f, 0.05f, 0.37f };
        const Rgb neonGroundTop { 0.05f, 0.0f, 0.09f }, neonGroundLow { 0.004f, 0.0f, 0.016f };
        // Day: a pale blue sky warming to peach at the horizon, a cream halo round the sun, the sea a soft blue grey
        // that takes the warm light far off.
        const Rgb daySkyTop { 0.74f, 0.83f, 0.95f }, daySkyLow { 0.99f, 0.9f, 0.82f }, dayBand { 1.0f, 0.8f, 0.64f };
        const Rgb dayHalo { 1.0f, 0.95f, 0.84f }, dayLine { 0.93f, 0.55f, 0.42f }, dayWarm { 1.0f, 0.84f, 0.68f };
        const Rgb daySeaFar { 0.93f, 0.89f, 0.88f }, daySeaNear { 0.79f, 0.85f, 0.93f };
        const Rgb lineColour = neon ? mix (orange, hot, 0.55f) : mix (orange, hot, 0.4f);
        const juce::Point<float> sunRest (cx, neon ? horizonY - sunR * 0.3f : horizonY + sunR * 0.2f);
        const float glowR = sunR * (neon ? 3.8f : 3.2f), corner = 10.0f;
        std::vector<float> columnGlow (static_cast<size_t> (w));
        for (int x = 0; x < w; ++x)
        {
            const float dx = ((static_cast<float> (x) + 0.5f) / s - cx) / (W * 0.22f);
            columnGlow[static_cast<size_t> (x)] = 0.35f + 0.65f * std::exp (-dx * dx);
        }
        const auto& tone = toneTable();
        for (int y = 0; y < h; ++y)
        {
            const float ly = (static_cast<float> (y) + 0.5f) / s;
            const bool sky = ly < horizonY;
            Rgb base;
            if (neon)
                base = sky ? mix (mix (neonTop, neonMid, smoothstep (0.0f, horizonY * 0.75f, ly)), neonLow, smoothstep (horizonY * 0.55f, horizonY, ly))
                           : mix (neonGroundTop, neonGroundLow, std::pow ((ly - horizonY) / (H - horizonY), 0.5f));
            else
                base = sky ? mix (mix (skyTop, skyLow, ly / horizonY), orange, 0.22f * smoothstep (horizonY - 46.0f, horizonY, ly))
                           : mix (groundTop, groundLow, (ly - horizonY) / (H - horizonY));
            const float bandK = sky ? smoothstep (horizonY - 46.0f, horizonY, ly) : 0.0f;
            const float dyl = (ly - horizonY) / (neon ? 1.2f : 1.6f);
            const float lineK = std::exp (-dyl * dyl);
            const float shade = ly < 9.0f ? 1.0f - 0.55f * (1.0f - ly / 9.0f) : 1.0f; // the screen is set into the panel
            const bool highlight = ly >= 0.5f && ly < 1.5f;
            // NEON's grid on the plane: lines across at fixed distances and lines running to the vanishing point,
            // each faded out before its lines crowd closer than a few pixels (no moire).
            const float depth = ! sky ? camH * fy / juce::jmax (0.05f, ly - horizonY) : 0.0f;
            constexpr float gridStep = 0.32f;
            float across = 0.0f;
            if (neon && ! sky)
            {
                const float fd = depth / gridStep;
                const float distPx = std::abs (fd - std::round (fd)) * gridStep * camH * fy / (depth * depth);
                const float gapPx = gridStep * camH * fy / (depth * depth);
                across = juce::jlimit (0.0f, 1.0f, 1.0f - distPx / 0.75f) * smoothstep (2.5f, 7.0f, gapPx);
            }
            for (int x = 0; x < w; ++x)
            {
                const float lx = (static_cast<float> (x) + 0.5f) / s;
                const float d = std::hypot (lx - sunRest.x, ly - sunRest.y);
                const float glow = d < glowR ? std::pow (1.0f - d / glowR, 2.4f) * (sky ? 1.0f : 0.45f) : 0.0f;
                const float line = lineK * columnGlow[static_cast<size_t> (x)];
                const float lineGain = neon ? 0.5f : 0.16f;
                Rgb c = plus (plus (base, scaled (orange, (neon ? 0.28f : 0.2f) * glow)), scaled (lineColour, lineGain * line));
                if (neon && ! sky)
                {
                    const float xw = (lx - cx) * depth / fy, fx = xw / gridStep;
                    const float distPx = std::abs (fx - std::round (fx)) * gridStep * fy / depth;
                    const float gapPx = gridStep * fy / depth;
                    const float along = juce::jlimit (0.0f, 1.0f, 1.0f - distPx / 0.75f) * smoothstep (2.5f, 7.0f, gapPx);
                    const float fade = 0.35f + 0.65f * smoothstep (0.0f, 1.0f, (ly - horizonY) / (H - horizonY));
                    c = plus (c, scaled (mix (orange, violet, 0.35f), 0.42f * juce::jmax (along, across) * fade));
                }
                c = scaled (c, shade);
                // The glass: a faint sheen across the left and a bright edge along the top.
                const bool sheen = lx < W * 0.46f - W * 0.16f * (ly / H);
                const float sheenK = sheen ? 1.0f - juce::jlimit (0.0f, 1.0f, (lx * W * 0.46f + ly * H) / (W * 0.46f * W * 0.46f + H * H)) : 0.0f;
                if (sheen)
                    c = mix (c, { 1.0f, 1.0f, 1.0f }, 0.055f * sheenK);
                if (highlight && lx >= corner && lx < W - corner)
                    c = mix (c, { 1.0f, 1.0f, 1.0f }, 0.13f);
                const float lit = 0.4f * glow + 0.2f * bandK + 0.2f * line;
                juce::uint8 b0[3], b1[3];
                if (day)
                {
                    Rgb dc = sky ? mix (mix (daySkyTop, daySkyLow, std::pow (ly / horizonY, 1.4f)), dayBand, 0.5f * bandK)
                                 : mix (daySeaFar, daySeaNear, std::pow ((ly - horizonY) / (H - horizonY), 0.7f));
                    dc = mix (dc, dayHalo, juce::jmin (1.0f, (sky ? 0.85f : 0.4f) * glow));
                    dc = mix (dc, dayLine, juce::jmin (1.0f, 0.4f * line));
                    const float inset = ly < 9.0f ? 0.14f * (1.0f - ly / 9.0f) : 0.0f; // the screen is set into the panel
                    dc = scaled (dc, 1.0f - inset);
                    if (sheen)
                        dc = mix (dc, { 1.0f, 1.0f, 1.0f }, 0.1f * sheenK);
                    if (highlight && lx >= corner && lx < W - corner)
                        dc = mix (dc, { 1.0f, 1.0f, 1.0f }, 0.5f);
                    toBytesLinear (dc, b0);
                    toBytesLinear (mix (dc, dayWarm, juce::jmin (1.0f, 0.55f * lit)), b1);
                }
                else
                {
                    toBytes (c.r, c.g, c.b, b0, tone);
                    toBytes (c.r + orange.r * lit, c.g + orange.g * lit, c.b + orange.b * lit, b1, tone);
                }
                // Kept in the image's own pixel layout, so a still row is one copy.
                reinterpret_cast<juce::PixelARGB*> (&field.still0[static_cast<size_t> ((y * w + x) * 4)])->setARGB (255, b0[0], b0[1], b0[2]);
                reinterpret_cast<juce::PixelARGB*> (&field.still1[static_cast<size_t> ((y * w + x) * 4)])->setARGB (255, b1[0], b1[1], b1[2]);
                if (b0[0] != b1[0] || b0[1] != b1[1] || b0[2] != b1[2])
                {
                    field.litMin[static_cast<size_t> (y)] = juce::jmin (field.litMin[static_cast<size_t> (y)], x);
                    field.litMax[static_cast<size_t> (y)] = juce::jmax (field.litMax[static_cast<size_t> (y)], x);
                }
            }
        }
    }

    auto stamp = juce::Time::getHighResolutionTicks();
    const bool profile = ! isThreadRunning(); // the tools' bench (one thread only)
    const auto mark = [&stamp, profile] (size_t section) {
        if (! profile)
            return;
        const auto now = juce::Time::getHighResolutionTicks();
        horizonProfile[section] += juce::Time::highResolutionTicksToSeconds (now - stamp) * 1000.0;
        stamp = now;
    };
    auto& buf = field.light; // only the moving light; zeroed again by the final pass
    const auto add = [&] (float lx, float ly, float radius, Rgb c, float intensity) {
        splat (buf, w, h, lx * s, ly * s, radius * s, c, intensity, field.spanMin, field.spanMax);
    };
    const float level = job.level, clock = job.clock;

    // Stars (night and NEON).
    for (uint32_t i = 0; i < (day ? 0u : (neon ? 80u : 110u)); ++i)
    {
        const float speed = 0.3f + hash01 (i * 5u + 3u);
        const float x = std::fmod (hash01 (i * 5u + 1u) * W + (still ? 0.0f : clock * 1.6f * speed), W);
        const float y = 4.0f + std::pow (hash01 (i * 5u + 2u), 1.6f) * (horizonY - 18.0f);
        const float twinkle = still ? 0.85f : 0.85f + 0.15f * std::sin (clock * (0.5f + 1.0f * hash01 (i * 5u + 4u)) + 40.0f * hash01 (i * 7u));
        const Rgb colour = neon ? mix (starlight, (i % 3u) == 0u ? cobalt : orange, 0.35f) : starlight;
        add (x, y, 0.45f + 0.5f * hash01 (i * 5u + 5u), colour, (0.25f + 0.55f * hash01 (i * 11u)) * twinkle);
    }
    mark (0);

    // The sun, rising a little with the level: a ball of light shaded like a sphere, its rim melting into the glow, a
    // light glitter on it and sparks off its upper rim. NEON: a gradient from gold to magenta, cut by slices that
    // widen toward the horizon and drift slowly down.
    const juce::Point<float> sun (cx, neon ? horizonY - sunR * 0.3f - level * sunR * 0.15f : horizonY + sunR * 0.2f - level * sunR * 0.35f);
    {
        const float outer = sunR * 1.3f; // where the rim's haze ends
        const int x0 = juce::jmax (0, static_cast<int> ((sun.x - outer) * s)), x1 = juce::jmin (w - 1, static_cast<int> ((sun.x + outer) * s) + 1);
        const int y0 = juce::jmax (0, static_cast<int> ((sun.y - outer) * s)), y1 = juce::jmin (h - 1, static_cast<int> (horizonY * s));
        const Rgb core { 1.0f, 0.97f, 0.88f }, rim { 0.96f, 0.44f, 0.14f }, low { 0.9f, 0.28f, 0.1f };
        // Day: a warm ball against the pale sky: pale gold facing the eye, deeper orange toward the rim and coral low down.
        const Rgb inkCore { 1.0f, 0.86f, 0.56f }, inkRim { 0.97f, 0.5f, 0.24f }, inkLow { 0.93f, 0.36f, 0.25f }, inkHalo { 1.0f, 0.78f, 0.58f };
        // NEON: gold at the top, coral in the middle, magenta at the horizon.
        const Rgb neonTop { 1.0f, 0.9f, 0.36f }, neonMid { 1.0f, 0.42f, 0.36f }, neonLow { 1.0f, 0.16f, 0.66f };
        const juce::Point<float> sheen (sun.x - sunR * 0.3f, sun.y - sunR * 0.38f); // the light side, for volume
        const float invR = 1.0f / sunR, invSheen = 1.0f / (sunR * 0.42f);
        const float sliceStart = sun.y - sunR * 0.25f, slicePeriod = sunR * 0.13f;
        const float sliceDrift = still ? 0.0f : std::fmod (clock * 0.18f, 1.0f);
        for (int y = y0; y <= y1; ++y)
        {
            const float ly = (static_cast<float> (y) + 0.5f) / s;
            if (ly >= horizonY)
                break;
            const float dy = ly - sun.y;
            const float air = juce::jlimit (0.0f, 1.0f, (ly - (sun.y - sunR)) / (2.0f * sunR)); // 0 at the top, 1 at the bottom
            // NEON's slices: how much of this row the cut takes (0 = none), soft-edged over a pixel.
            float cut = 0.0f;
            if (neon && ly > sliceStart)
            {
                const float rel = juce::jlimit (0.0f, 1.0f, (ly - sliceStart) / juce::jmax (1.0f, horizonY - sliceStart));
                const float gapFrac = 0.1f + 0.42f * rel;
                const float ph = std::fmod ((ly - sliceStart) / slicePeriod - sliceDrift + 1.0f, 1.0f);
                const float edgePx = juce::jmin (ph, gapFrac - ph) * slicePeriod;
                cut = ph < gapFrac ? juce::jlimit (0.0f, 1.0f, edgePx * s + 0.5f) : 0.0f;
            }
            field.spanMin[static_cast<size_t> (y)] = juce::jmin (field.spanMin[static_cast<size_t> (y)], x0);
            field.spanMax[static_cast<size_t> (y)] = juce::jmax (field.spanMax[static_cast<size_t> (y)], x1);
            for (int x = x0; x <= x1; ++x)
            {
                const float lx = (static_cast<float> (x) + 0.5f) / s;
                const float rn = std::sqrt ((lx - sun.x) * (lx - sun.x) + dy * dy) * invR; // 1 at the rim
                if (rn >= 1.3f)
                    continue;
                Rgb c;
                float amount;
                const float haloAtRim = 0.3f * (0.8f + 0.4f * level);
                if (day)
                {
                    if (rn < 1.0f)
                    {
                        const float mu = std::sqrt (1.0f - rn * rn);
                        Rgb ink = mix (inkCore, inkRim, std::pow (1.0f - mu, 0.8f));
                        ink = mix (ink, inkLow, air * air * 0.6f);
                        const float sx = (lx - sheen.x) * invSheen, sy = (ly - sheen.y) * invSheen;
                        ink = mix (ink, { 1.0f, 1.0f, 1.0f }, 0.55f * std::exp (-(sx * sx + sy * sy))); // the lit side
                        c = absorbanceOf (ink);
                        amount = juce::jmax (smoothstep (1.0f, 0.97f, rn), 0.35f);
                    }
                    else
                    {
                        const float f = 1.0f - (rn - 1.0f) / 0.3f;
                        c = absorbanceOf (inkHalo);
                        amount = 0.35f * f * f;
                    }
                }
                else if (neon)
                {
                    // The gradient runs over the part above the horizon: gold at the top, magenta where it sets.
                    const float seen = juce::jlimit (0.0f, 1.0f, (ly - (sun.y - sunR)) / juce::jmax (1.0f, horizonY - (sun.y - sunR)));
                    const Rgb grad = seen < 0.5f ? mix (neonTop, neonMid, seen * 2.0f) : mix (neonMid, neonLow, (seen - 0.5f) * 2.0f);
                    if (rn < 1.0f)
                    {
                        const float mu = std::sqrt (1.0f - rn * rn);
                        c = mix (grad, hot, 0.15f * mu * (1.0f - seen));
                        const float body = (0.8f - 0.22f * seen) * smoothstep (1.0f, 0.97f, rn);
                        amount = juce::jmax (body * (1.0f - cut), haloAtRim * (1.0f - 0.85f * cut));
                    }
                    else
                    {
                        const float f = 1.0f - (rn - 1.0f) / 0.3f;
                        c = mix (grad, neonLow, 0.5f);
                        amount = haloAtRim * 1.3f * f * f;
                    }
                }
                else if (rn < 1.0f)
                {
                    const float mu = std::sqrt (1.0f - rn * rn);   // facing the eye: 1 at the centre, 0 at the rim
                    const float limb = 1.0f - 0.62f * (1.0f - mu); // limb darkening
                    c = mix (core, rim, std::pow (1.0f - mu, 0.7f));
                    c = mix (c, low, air * air * 0.55f);
                    const float sx = (lx - sheen.x) * invSheen, sy = (ly - sheen.y) * invSheen;
                    const float lit = 0.22f * std::exp (-(sx * sx + sy * sy));
                    c = { c.r + lit, c.g + lit, c.b + lit * 0.9f };
                    amount = juce::jmax (0.72f * limb * smoothstep (1.0f, 0.96f, rn), haloAtRim); // no dip where the disc meets the haze
                }
                else
                {
                    // The rim melts into the glow.
                    const float f = 1.0f - (rn - 1.0f) / 0.3f;
                    c = mix (rim, low, air * 0.5f);
                    amount = haloAtRim * f * f;
                }
                const float k = amount * lightUnit;
                auto* p = &buf[static_cast<size_t> ((y * w + x) * 3)];
                p[0] = static_cast<juce::uint16> (juce::jmin (65535, p[0] + static_cast<int> (c.r * k + 0.5f)));
                p[1] = static_cast<juce::uint16> (juce::jmin (65535, p[1] + static_cast<int> (c.g * k + 0.5f)));
                p[2] = static_cast<juce::uint16> (juce::jmin (65535, p[2] + static_cast<int> (c.b * k + 0.5f)));
            }
        }
        // A light glitter: few grains, faint, kept off the rim (NEON's sun is a flat gradient: none).
        const float spin = still ? 0.0f : clock * 0.05f;
        for (uint32_t i = 0; i < (neon ? 0u : 240u); ++i)
        {
            const float a = juce::MathConstants<float>::twoPi * hash01 (i * 3u + 101u) + spin;
            const float rr = std::sqrt (hash01 (i * 3u + 102u)) * sunR * 0.88f;
            const float x = sun.x + std::cos (a) * rr, y = sun.y + std::sin (a) * rr;
            if (y > horizonY - 0.5f)
                continue;
            add (x, y, 0.7f, day ? absorbanceOf ({ 1.0f, 0.84f, 0.6f }) : core, 0.12f);
        }
        const float life = 2.6f;
        const float sparkClock = still ? clock * 0.4f : clock;
        for (uint32_t i = 0; i < (still ? 40u : 80u); ++i)
        {
            const float p = std::fmod (sparkClock / (life * (0.7f + 0.6f * hash01 (i * 4u + 201u))) + hash01 (i * 4u + 202u), 1.0f);
            const float a = juce::MathConstants<float>::pi * (1.06f + 0.88f * hash01 (i * 4u + 203u)); // the upper rim
            const float reach = p * 24.0f * (0.5f + hash01 (i * 4u + 204u));
            const float x = sun.x + std::cos (a) * (sunR * 1.05f + reach), y = sun.y + std::sin (a) * (sunR * 1.05f + reach) - p * 9.0f;
            if (y > horizonY)
                continue;
            const Rgb spark = day ? absorbanceOf (mix ({ 0.98f, 0.7f, 0.4f }, { 0.93f, 0.45f, 0.3f }, p))
                                  : (neon ? mix (hot, (i % 2u) == 0u ? orange : cobalt, p) : mix (hot, orange, p));
            add (x, y, 0.7f, spark, (1.0f - p) * (1.0f - p) * (0.12f + 0.55f * level));
        }
    }
    mark (1);

    // The sea: a sheet of grains on swells rolling in toward the listener, spanning the whole width from the front to
    // the horizon. Each grain circles as the waves pass (Gerstner waves, crests sharpen), the sound raises a ridge at
    // its frequency along the front and recedes toward the horizon, loud crests break into foam and spray, and the facets that tilt the
    // sun's light toward the eye glitter along its path.
    const float frac = juce::jlimit (0.0f, 0.999f, job.acc / rowPeriod (still));
    const float sunElev = 0.04f + 0.08f * level; // the sun climbs a little with the level
    const float tWave = still ? clock * 0.35f : clock;
    const auto& waves = seaWaves();
    float ampSum = 0.0f;
    for (const auto& wv : waves)
        ampSum += wv.amp;
    const Rgb waterNear = neon ? mix (cobalt, { 0.02f, 0.1f, 0.3f }, 0.2f) : mix (cobalt, { 0.05f, 0.12f, 0.3f }, 0.35f);
    const Rgb waterFar = neon ? mix (orange, violet, 0.3f) : mix (orange, cobalt, 0.2f); // far off, the water mirrors the sky
    const Rgb sunlight = neon ? mix (orange, rgbOf (emissive (t.amber)), 0.45f) : mix (orange, hot, 0.55f);
    // Day: blue ink near, warm ink far off and along the sun's path, gold where the crests catch it.
    const Rgb inkNear { 0.2f, 0.36f, 0.72f }, inkFar { 0.92f, 0.6f, 0.5f }, inkPath { 0.97f, 0.6f, 0.26f }, inkHot { 0.99f, 0.76f, 0.38f };
    const float colStep = 1.0f / static_cast<float> (columns - 1);
    for (int i = 0; i < seaRows; ++i)
    {
        // Rows by 1 / distance, crowding toward the horizon as a real sea does.
        const float z = 0.022f + 0.978f * std::pow ((static_cast<float> (i) + 0.5f) / static_cast<float> (seaRows), 1.3f);
        const float distance = 1.0f / z;
        const float fade = (0.5f + 0.5f * smoothstep (0.02f, 0.12f, z)) * (1.0f - 0.25f * smoothstep (0.95f, 1.0f, z));
        // The sound at this distance: the live spectrum along the front, over the frequency axis, each moment then
        // receding toward the horizon (what is heard now is where it is seen at full size, with no delay).
        const float ageF = juce::jlimit (0.0f, static_cast<float> (layers) - 1.001f, (1.0f - z) * static_cast<float> (layers) - frac);
        const int a0 = static_cast<int> (ageF);
        const float af = ageF - static_cast<float> (a0);
        const auto& nearRow = job.history[static_cast<size_t> ((job.head - a0 + layers) % layers)];
        const auto& farRow = job.history[static_cast<size_t> ((job.head - a0 - 1 + 2 * layers) % layers)];
        const float grain = (neon ? 0.5f : 0.55f) + (neon ? 0.95f : 1.05f) * z;
        const auto water = day ? mix (inkFar, inkNear, smoothstep (0.0f, 0.75f, z)) : mix (waterFar, waterNear, smoothstep (0.0f, 0.95f, z));
        const float pathHalf = W * 0.045f * (0.35f + 1.9f * z); // the sun's path: narrow at the horizon, wide in front
        for (int c = -2; c < columns + 2; ++c) // a little past both edges, so the swell's sway never opens a gap
        {
            const float u = static_cast<float> (c) * colStep; // a regular grid: the waves alone move the grains
            const float bin = juce::jlimit (0.0f, static_cast<float> (bins - 1) - 0.001f, u * static_cast<float> (bins - 1));
            const int b0 = static_cast<int> (bin);
            const float bf = bin - static_cast<float> (b0);
            const auto at = [b0, bf] (const Row& r) {
                return r[static_cast<size_t> (b0)] + (r[static_cast<size_t> (b0 + 1)] - r[static_cast<size_t> (b0)]) * bf;
            };
            const float sound = at (nearRow) + (at (farRow) - at (nearRow)) * af;
            const float swell = 1.0f + 1.4f * sound;
            const float x0 = (W * u - W * 0.5f) / (z * fy); // world position of the grain at rest
            const float d0 = distance;
            float height = 0.0f, dx = 0.0f, dd = 0.0f, slopeX = 0.0f, slopeD = 0.0f;
            for (const auto& wv : waves)
            {
                const float phase = wv.k * (wv.dirX * x0 + wv.dirD * d0) - wv.omega * tWave + wv.phase;
                const float sn = fastSin (phase), cs = fastSin (phase + juce::MathConstants<float>::halfPi);
                const float a = wv.amp * swell;
                height += a * sn;
                dx += 0.8f * a * wv.dirX * cs; // the grain's orbit: forward on the crest, back in the trough
                dd += 0.8f * a * wv.dirD * cs;
                slopeX += a * wv.k * wv.dirX * cs;
                slopeD += a * wv.k * wv.dirD * cs;
            }
            const float crest = juce::jlimit (0.0f, 1.0f, 0.5f + 0.5f * height / (ampSum * swell));
            const float lift = 0.42f * sound; // the sound's own ridge, where its frequencies are
            const float zz = 1.0f / juce::jmax (0.3f, d0 + dd);
            const float x = cx + (x0 + dx) * zz * fy;
            const float y = horizonY + (camH - height - lift) * zz * fy;
            // Glitter: the facets that reflect the sun into the eye (half-way between the two directions).
            const float needX = 0.35f * x0 / (camH + sunElev * d0);
            const float needD = 0.5f * (sunElev - camH / d0);
            const float ex = (slopeX - needX) * 3.2f, ed = (slopeD - needD) * 3.2f; // broad, so the glitter swells and fades instead of flashing
            const float e2 = ex * ex + ed * ed;
            const float glint = e2 < 9.0f ? std::exp (-e2) * (0.6f + 0.8f * level) : 0.0f;
            const float foam = smoothstep (0.8f, 0.97f, crest) * smoothstep (0.14f, 0.45f, sound);
            // Under the sun the water shimmers: the crests facing it catch the light in a broad column.
            const float off = (x - cx) / pathHalf;
            const float path = off * off < 9.0f ? std::exp (-off * off) * (0.35f + 0.65f * crest) * (0.75f + 0.5f * level) : 0.0f;
            auto colour = mix (water, day ? inkPath : sunlight, juce::jmin (0.95f, path * 1.3f));
            colour = mix (colour, day ? inkHot : hot, juce::jmin (0.9f, juce::jmax (foam * 0.85f, glint) + 0.2f * crest * crest));
            const float intensity = fade * (0.3f + 0.45f * z) * (0.5f + 0.7f * crest) * (1.0f + 3.0f * path)
                                    + fade * (1.0f * glint + 0.6f * foam) * (0.45f + 0.55f * z);
            if (day)
                add (x, y, grain * (1.0f + 0.35f * foam), absorbanceOf (colour), 0.95f * juce::jmin (1.0f, 1.3f * intensity));
            else
                add (x, y, grain * (1.0f + 0.35f * foam), colour, intensity * (neon ? 1.15f : 1.0f));
        }
    }
    mark (2);

    // Into the image, row by row: copy the still row, blend the part the level lights between its two baked extremes,
    // then add the grains where they touched (and clear them for the next frame).
    static_assert (sizeof (juce::PixelARGB) == 4, "the still rows are copied as packed ARGB");
    const int level8 = juce::jlimit (0, 256, juce::roundToInt (level * 256.0f));
    juce::Image::BitmapData bd (target, juce::Image::BitmapData::writeOnly);
    jassert (bd.pixelStride == 4);
    // Raw pointers held in locals: every byte store may alias anything, and MSVC would otherwise reload each vector.
    juce::uint16* const light = buf.data();
    const juce::uint8* const still0 = field.still0.data();
    const juce::uint8* const still1 = field.still1.data();
    const auto& tone = toneTable();
    const auto& fromByte = inverseTone();
    const float* const pass = transmittance().data();
    constexpr float perUnit = 1.0f / lightUnit;
    for (int y = 0; y < h; ++y)
    {
        juce::uint8* const line = bd.getLinePointer (y);
        const int row = y * w;
        std::memcpy (line, still0 + row * 4, static_cast<size_t> (w) * 4);
        const int litLo = field.litMin[static_cast<size_t> (y)], litHi = field.litMax[static_cast<size_t> (y)];
        if (level8 > 0)
            for (int j = litLo * 4; j < (litHi + 1) * 4; ++j) // the alpha bytes are 255 in both: they stay 255
            {
                const int a = still0[row * 4 + j];
                line[j] = static_cast<juce::uint8> (a + (((still1[row * 4 + j] - a) * level8) >> 8));
            }
        const int lo = juce::jmax (0, field.spanMin[static_cast<size_t> (y)]), hi = juce::jmin (w - 1, field.spanMax[static_cast<size_t> (y)]);
        field.spanMin[static_cast<size_t> (y)] = w;
        field.spanMax[static_cast<size_t> (y)] = -1;
        for (int x = lo; x <= hi; ++x)
        {
            juce::uint16* const m = light + (row + x) * 3;
            if ((m[0] | m[1] | m[2]) == 0)
                continue;
            auto* px = reinterpret_cast<juce::PixelARGB*> (line + x * 4);
            if (day)
            {
                // Ink: the ground shows through by exp (-absorbance), 4096 per unit, the table 256 per unit.
                const auto through = [pass] (juce::uint8 v, juce::uint16 a) { return static_cast<juce::uint8> (static_cast<float> (v) * pass[a >> 4] + 0.5f); };
                px->setARGB (255, through (px->getRed(), m[0]), through (px->getGreen(), m[1]), through (px->getBlue(), m[2]));
                m[0] = m[1] = m[2] = 0;
                continue;
            }
            juce::uint8 rgb[3];
            toBytes (fromByte[px->getRed()] + static_cast<float> (m[0]) * perUnit, fromByte[px->getGreen()] + static_cast<float> (m[1]) * perUnit,
                     fromByte[px->getBlue()] + static_cast<float> (m[2]) * perUnit, rgb, tone);
            m[0] = m[1] = m[2] = 0;
            px->setARGB (255, rgb[0], rgb[1], rgb[2]);
        }
    }
    mark (3);
}

void HorizonScreen::paint (juce::Graphics& g)
{
    LayoutScope scope (this, "horizon");
    const auto& t = theme();
    const auto r = getLocalBounds().toFloat().reduced (2.0f);
    recordShape (r);
    {
        // Only the bezel: the field covers the screen, with the glass and inner shade baked into it.
        juce::Path bezel;
        bezel.addRoundedRectangle (r.expanded (1.6f), 11.6f);
        bezel.addRoundedRectangle (r, 10.0f);
        bezel.setUsingNonZeroWinding (false);
        g.setGradientFill (juce::ColourGradient (t.shadow.withAlpha (t.dark ? 0.8f : 0.25f), 0.0f, r.getY() - 2.0f,
                                                 t.dark ? juce::Colour (0x18ffffff) : juce::Colours::white, 0.0f, r.getBottom() + 2.0f, false));
        g.fillPath (bezel);
        if (t.neon)
        {
            // NEON: the screen edged with a thin lit line.
            g.setColour (t.cobalt.withAlpha (0.35f));
            g.drawRoundedRectangle (r.expanded (2.2f), 12.2f, 1.0f);
        }
    }
    juce::Graphics::ScopedSaveState clip (g);
    {
        juce::Path p;
        p.addRoundedRectangle (r, 10.0f);
        g.reduceClipRegion (p);
    }
    paintScale = juce::jlimit (1.0f, 3.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    if (! isThreadRunning() && ! recording)
    {
        // Not on screen yet (or a tool's snapshot): render here.
        renderField (makeJob (paintScale), back);
        const juce::ScopedLock sl (imageLock);
        std::swap (front, back);
    }
    {
        const auto t0 = juce::Time::getHighResolutionTicks();
        const juce::ScopedLock sl (imageLock);
        if (front.isValid())
        {
            g.setOpacity (1.0f); // drawImage takes the current colour's opacity
            g.drawImage (front, r, juce::RectanglePlacement::stretchToFit);
        }
        if (! isThreadRunning())
            horizonProfile[4] += juce::Time::highResolutionTicksToSeconds (juce::Time::getHighResolutionTicks() - t0) * 1000.0;
    }

    // Birds, drawn crisp over the light (NEON's sky has none).
    if (! t.neon)
        for (int i = 0; i < 5; ++i)
        {
            const float fi = static_cast<float> (i);
            const float x = r.getX() + std::fmod (60.0f + fi * 140.0f + clockNow * (7.0f + fi * 1.3f), r.getWidth() + 60.0f) - 30.0f;
            const float y = r.getY() + 16.0f + fi * 6.0f + std::sin (clockNow * 0.6f + fi) * 3.0f;
            const float flap = reducedMotion ? 0.6f : std::sin (clockNow * 6.0f + fi * 1.7f);
            juce::Path b;
            b.startNewSubPath (x - 4.5f, y - 2.2f * flap);
            b.quadraticTo (x - 2.0f, y - 0.5f, x, y);
            b.quadraticTo (x + 2.0f, y - 0.5f, x + 4.5f, y - 2.2f * flap);
            g.setColour (t.dark ? t.screenCaption.withAlpha (0.85f) : juce::Colour (0xff3d4654).withAlpha (0.75f));
            g.strokePath (b, juce::PathStrokeType (1.0f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        }

    // Frequency scale under the front of the sea.
    const float halfW = r.getWidth() * 0.5f;
    const std::pair<float, const char*> marks[] { { 50.0f, "50" },   { 100.0f, "100" }, { 200.0f, "200" }, { 500.0f, "500" },
                                                  { 1000.0f, "1k" }, { 2000.0f, "2k" }, { 5000.0f, "5k" }, { 10000.0f, "10k" } };
    for (const auto& [hz, text] : marks)
    {
        const float x = r.getCentreX() - halfW + 2.0f * halfW * std::log (hz / 30.0f) / std::log (16000.0f / 30.0f);
        g.setColour (t.dark ? t.screenGrid : t.shadow.withAlpha (0.3f));
        g.fillRect (x, r.getBottom() - 16.0f, 1.0f, 3.0f);
        drawText (g, text, { x - 14.0f, r.getBottom() - 13.0f, 28.0f, 10.0f }, Fonts::mono (7.0f), t.dark ? t.screenCaption : t.caption,
                  juce::Justification::centred);
    }
}

} // namespace augur5::spatial
