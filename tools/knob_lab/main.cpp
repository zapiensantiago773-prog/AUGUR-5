// augur_knob_lab: renders AUGUR-5's knobs, keys, plates and case as modelled 3D objects (no lights on them): a small
// ray tracer over signed distance fields, with a studio of lights and reflections, ambient occlusion and each part's
// soft shadow on the panel. Ported from PYTHIA 32's knob lab, with AUGUR's themes (WHITE, DARK, NEON) and colours.
//
//   augur_knob_lab sheet <out.png> [tile px]   every style in every candidate finish, on its panel with a printed
//                                              scale: the line in a section colour, then in the theme's ink
//   augur_knob_lab cases <out dir> <white.png> <dark.png> <neon.png>
//                                              the case's candidate finishes, each theme's cheeks laid on a snapshot
//                                              of that theme (augur_spatial_check --snapshot ... 1)
//   augur_knob_lab assets <dir>               the interface's knob bodies (plugin/spatial/KnobArt.h):
//                                              knob_<style>_<theme>.png
//   augur_knob_lab parts <dir>                its keys, section plates, screws and fader caps: key_<theme>.png (up,
//                                              pressed), plate_<theme>.png, screw_<theme>.png, fader_<theme>.png
//   augur_knob_lab case <dir>                 the case's cheeks: cheek_<theme>.png (the left cheek, then the right)
//   augur_knob_lab hardware <dir>             the rest: wheel_<theme>.png (one rib's turns), white_<theme>.png and
//                                              black_<theme>.png (a key up, then held), led_<theme>.png,
//                                              slider_<theme>.png
//
// JUCE only reads and writes the PNG files.

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <cstring>
#include <functional>
#include <string>
#include <thread>
#include <vector>

#include <juce_graphics/juce_graphics.h>

#include "KnobArt.h"

namespace
{
constexpr float pi = 3.14159265358979f;

struct V3
{
    float x = 0.0f, y = 0.0f, z = 0.0f;
};
V3 operator+ (V3 a, V3 b) { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
V3 operator- (V3 a, V3 b) { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
V3 operator* (V3 a, float s) { return { a.x * s, a.y * s, a.z * s }; }
V3 operator* (V3 a, V3 b) { return { a.x * b.x, a.y * b.y, a.z * b.z }; }
float dot (V3 a, V3 b) { return a.x * b.x + a.y * b.y + a.z * b.z; }
float length (V3 a) { return std::sqrt (dot (a, a)); }
V3 normalise (V3 a) { return a * (1.0f / std::max (1.0e-9f, length (a))); }
V3 cross (V3 a, V3 b) { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
V3 mix (V3 a, V3 b, float t) { return a + (b - a) * t; }
V3 reflect (V3 i, V3 n) { return i - n * (2.0f * dot (i, n)); }
float clamp01 (float v) { return std::clamp (v, 0.0f, 1.0f); }
float smoothstep (float a, float b, float x)
{
    const float t = clamp01 ((x - a) / (b - a));
    return t * t * (3.0f - 2.0f * t);
}
V3 rgb (std::uint32_t c) // sRGB hex to linear
{
    const auto lin = [] (std::uint32_t v) { return std::pow (static_cast<float> (v) / 255.0f, 2.2f); };
    return { lin ((c >> 16) & 255u), lin ((c >> 8) & 255u), lin (c & 255u) };
}

//==============================================================================
// Shapes: distances in (r, z) around the knob's axis, and in the plane.
float roundBox2 (float x, float y, float hx, float hy, float round)
{
    const float qx = std::abs (x) - (hx - round), qy = std::abs (y) - (hy - round);
    return std::sqrt (std::max (qx, 0.0f) * std::max (qx, 0.0f) + std::max (qy, 0.0f) * std::max (qy, 0.0f)) + std::min (std::max (qx, qy), 0.0f) - round;
}
// A solid of revolution: radius R from z0 to z1, its edges rounded.
float cylinder (float r, float z, float R, float z0, float z1, float round) { return roundBox2 (r, z - 0.5f * (z0 + z1), R, 0.5f * (z1 - z0), round); }
// A cone from radius rb at z0 to rt at z1, its edges rounded (a close bound, not exact).
float cone (float r, float z, float rb, float rt, float z0, float z1, float round)
{
    const float t = clamp01 ((z - z0) / (z1 - z0));
    const float slope = (rb - rt) / (z1 - z0);
    const float side = (r - (rb + (rt - rb) * t) + round) / std::sqrt (1.0f + slope * slope);
    const float cap = std::max (z0 - z, z - z1) + round;
    return std::sqrt (std::max (side, 0.0f) * std::max (side, 0.0f) + std::max (cap, 0.0f) * std::max (cap, 0.0f)) + std::min (std::max (side, cap), 0.0f) - round;
}
float smin (float a, float b, float k)
{
    const float h = clamp01 (0.5f + 0.5f * (b - a) / k);
    return b + (a - b) * h - k * h * (1.0f - h);
}
// Ridges for a knurl: 1 on the cut, 0 on the land.
float knurl (float theta, int n, float sharp) { return smoothstep (sharp, 1.0f, 0.5f + 0.5f * std::cos (static_cast<float> (n) * theta)); }
// A box with rounded corners seen from above (corner) and rounded edges (round), outer half sizes hx, hy, from z0 to z1.
float roundedSlab (V3 p, float hx, float hy, float corner, float z0, float z1, float round)
{
    const float d2 = roundBox2 (p.x, p.y, hx - round, hy - round, std::max (corner - round, 1.0e-4f));
    const float wz = std::abs (p.z - 0.5f * (z0 + z1)) - (0.5f * (z1 - z0) - round);
    return std::sqrt (std::max (d2, 0.0f) * std::max (d2, 0.0f) + std::max (wz, 0.0f) * std::max (wz, 0.0f)) + std::min (std::max (d2, wz), 0.0f) - round;
}
// A hexagon in the plane, r its inner radius.
float hex2 (float x, float y, float r)
{
    const float kx = -0.866025404f, ky = 0.5f, kz = 0.577350269f;
    x = std::abs (x);
    y = std::abs (y);
    const float d = 2.0f * std::min (kx * x + ky * y, 0.0f);
    x -= d * kx;
    y -= d * ky;
    x -= std::clamp (x, -kz * r, kz * r);
    y -= r;
    return std::sqrt (x * x + y * y) * (y < 0.0f ? -1.0f : 1.0f);
}

//==============================================================================
enum Part
{
    panel,
    body,
    cap,
    paint,
    engraved, // a line cut into metal and filled dark
    print,
    keycap,
    hole, // a key's cut-out: its walls and floor
    plate,
    bevel, // a plate's rounded top edge, machined through the coat to the metal
    screw,
    cheekBody, // the case's cheeks
    cheekTrim, // a cheek's inner top edge (ECLIPSE: machined to its gold)
    rubber,    // a wheel's grip
    ivory,     // the keyboard's white keys (the theme's colour)
    ebony,     // its black keys
    lens       // an LED's dome
};

struct Hit
{
    float d;
    Part part;
};
Hit closer (Hit a, Hit b) { return a.d < b.d ? a : b; }

// A knob style: its distance (in the knob's own frame, pointer along +y) and where paint goes.
struct Style
{
    const char* name;
    float height;
    std::function<Hit (V3)> shape;
};

// The pointer line painted on a top face at height zTop: from radius r0 to r1, half width w.
bool onPointer (V3 p, float zTop, float r0, float r1, float w) { return p.z > zTop - 0.02f && p.y > r0 && p.y < r1 && std::abs (p.x) < w; }
namespace KA = augur5::spatial::knobart;
using KS = KA::Style;
const KA::Geometry& art (KS s) { return KA::geometry[static_cast<int> (s)]; }
bool onPointer (V3 p, const KA::Geometry& g) { return onPointer (p, g.pointerZ, g.pointerFrom, g.pointerTo, g.pointerHalfWidth); }

std::vector<Style> styles()
{
    std::vector<Style> s;
    // 01 Fine knurl: a straight cylinder with a fine knurl, a turned ring on the top, a spun metal centre.
    s.push_back ({ "KNURL", 0.78f, [] (V3 p) {
                      const float r = std::sqrt (p.x * p.x + p.y * p.y), th = std::atan2 (p.y, p.x);
                      const float cut = 0.035f * knurl (th, 40, 0.35f) * smoothstep (0.70f, 0.64f, p.z);
                      float d = cylinder (r + cut, p.z, 0.92f, 0.0f, 0.74f, 0.05f);
                      d = std::max (d, -(std::sqrt ((r - 0.62f) * (r - 0.62f) + (p.z - 0.745f) * (p.z - 0.745f)) - 0.028f));
                      const Hit b { d, onPointer (p, art (KS::knurl)) ? paint : body };
                      const Hit c { cylinder (r, p.z, 0.46f, 0.66f, 0.755f, 0.012f), cap };
                      return closer (b, c);
                  } });
    // 06 Two-tier: a knurled skirt under a smooth cap with a spun metal top; the pointer is painted down the skirt too.
    s.push_back ({ "SKIRT", 0.80f, [] (V3 p) {
                      const float r = std::sqrt (p.x * p.x + p.y * p.y), th = std::atan2 (p.y, p.x);
                      const float cut = 0.04f * knurl (th, 32, 0.45f) * smoothstep (0.25f, 0.20f, p.z);
                      const float skirt = cylinder (r + cut, p.z, 0.98f, 0.0f, 0.27f, 0.035f);
                      const float upper = cone (r, p.z, 0.70f, 0.64f, 0.18f, 0.78f, 0.06f);
                      const float d = smin (skirt, upper, 0.03f);
                      const bool line = (std::abs (p.x) < 0.035f && p.y > 0.0f && p.z < 0.28f && r > 0.72f) || onPointer (p, art (KS::skirt));
                      const Hit b { d, line ? paint : body };
                      const Hit c { cylinder (r, p.z, 0.50f, 0.70f, 0.792f, 0.012f), cap };
                      return closer (b, c);
                  } });
    // 05 Tapered turret: a cone, its top rounded, a metal top with the pointer engraved in paint.
    s.push_back ({ "TURRET", 0.82f, [] (V3 p) {
                      const float r = std::sqrt (p.x * p.x + p.y * p.y);
                      const Hit b { cone (r, p.z, 0.96f, 0.66f, 0.0f, 0.80f, 0.07f), body };
                      const Hit c { cylinder (r, p.z, 0.54f, 0.72f, 0.812f, 0.015f), onPointer (p, art (KS::turret)) ? engraved : cap };
                      return closer (b, c);
                  } });
    return s;
}

//==============================================================================
// Materials of a theme.
struct Material
{
    V3 colour;
    float metal, rough;
    bool spun;          // lathe-turned metal: highlights stretched across the turning
    float sheen = 1.0f; // the studio's reflection and the lights' highlights, scaled
    float f0 = 0.04f;   // a coat's reflectance facing the camera
    float box = 1.0f;   // the soft box's spread in its reflection (a flat face of a key or plate misses a narrower box)
    bool brushedY = false; // with spun: brushed along the case's length (a cheek), not turned round an axis
    float bounce = 0.0f;   // light from the room on faces turned sideways (a cheek's walls)
};

struct Look
{
    const char* name;
    Material body, cap, paint, engraving;
    V3 panelTop, panelPrint;
    Material key {}, plate {}, bevel {}, screw {}; // the keys, the section plates, their edges and screws (withParts)
    V3 hole {};                         // a key's cut-out
    // The case's cheeks (withCase): their material, the trim on their inner top edge (trimmed), or walnut's grain.
    Material cheek {}, trim {};
    bool trimmed = false, walnut = false, speckled = false;
    V3 earlywood {}, latewood {};
    // The section colours (Look.cpp: orange, cobalt, teal) and the theme's ink: the lines the sheet paints.
    std::uint32_t accents[3] {};
    std::uint32_t ink = 0;
    // The rest of the hardware (withHardware): the wheels' rubber, the keyboard's keys, the LEDs' lenses.
    Material grip {}, white {}, black {}, glass {};
};

// The finishes of each theme's knobs: the body, the turned top, the line (painted; a section colour by default) and
// an engraving's fill. The panel is the theme's section colour (Look.cpp: slabTop), its print the caption colour.
Look makeLook (const char* name, Material body, Material cap, std::uint32_t panel, std::uint32_t print, std::uint32_t a0, std::uint32_t a1,
               std::uint32_t a2, std::uint32_t ink)
{
    Look l { name, body, cap, { rgb (a0), 0.0f, 0.5f, false }, { rgb (a0), 0.0f, 0.35f, false }, rgb (panel), rgb (print) };
    l.accents[0] = a0;
    l.accents[1] = a1;
    l.accents[2] = a2;
    l.ink = ink;
    return l;
}

// The three themes, in ThemeId's order (KnobArt.h: themeNames).
//   WHITE: a white satin body (a coat on a white panel) with a turned aluminium top.
//   DARK: a graphite satin body with a turned aluminium top.
//   NEON: a violet anodised body with a turned violet-steel top.
std::vector<Look> looks()
{
    return {
        makeLook ("WHITE", { rgb (0xe6e9ee), 0.0f, 0.36f, false }, { rgb (0xc8cdd5), 1.0f, 0.22f, true }, 0xffffff, 0x5e636b, 0xf07c22, 0x3a6fd8, 0x14a38b,
                  0x14161b),
        makeLook ("DARK", { rgb (0x1a1d23), 0.0f, 0.40f, false }, { rgb (0xb4bcc8), 1.0f, 0.24f, true }, 0x20242d, 0x8c95a4, 0xff8a3d, 0x5b9bff, 0x2fd3b0,
                  0xf1f3f7),
        makeLook ("NEON", { rgb (0x3a2f6e), 1.0f, 0.38f, false }, { rgb (0x9089c8), 1.0f, 0.26f, true }, 0x15132c, 0xa49ccc, 0xff42d4, 0x2bd6ff, 0x35ffb4,
                  0xf7f4ff),
    };
}

// The candidate finishes on the sheet: each theme's, and a second WHITE (an all-metal knob: a bead-blasted aluminium
// body under a polished turned top).
std::vector<Look> withParts (std::vector<Look> all);
std::vector<Look> sheetLooks()
{
    auto all = withParts (looks());
    auto metal = all[0];
    metal.name = "WHITE METAL";
    metal.body = { rgb (0xbfc4cc), 1.0f, 0.42f, false };
    metal.cap = { rgb (0xd6dae0), 1.0f, 0.16f, true };
    all.insert (all.begin() + 1, metal);
    return all;
}

//==============================================================================
// A picture's area on the view plane: u across, w up the screen (w = y cos(tilt) + z sin(tilt)), in the model's units.
struct Frame
{
    float u0, u1, w0, w1;
};

struct Scene
{
    std::function<Hit (V3)> object; // the modelled thing (the panel apart)
    std::function<Hit (V3)> ground; // the panel under it
    const Look& look;
    bool withPanel; // the panel drawn (a picture) or only the shadow on it (a sprite)
    Frame fadeFrame;               // the shadow on the panel fades out before these edges
    float fadeFrom, fadeTo;        // (distances from the edge, units)

    Hit map (V3 p) const { return closer (object (p), ground (p)); }
    float distance (V3 p) const { return map (p).d; }
    V3 normal (V3 p) const
    {
        constexpr float e = 6.0e-4f;
        return normalise ({ distance ({ p.x + e, p.y, p.z }) - distance ({ p.x - e, p.y, p.z }), distance ({ p.x, p.y + e, p.z }) - distance ({ p.x, p.y - e, p.z }),
                            distance ({ p.x, p.y, p.z + e }) - distance ({ p.x, p.y, p.z - e }) });
    }
    float occlusion (V3 p, V3 n) const
    {
        float o = 0.0f, w = 1.0f;
        for (int i = 1; i <= 5; ++i)
        {
            const float h = 0.025f * static_cast<float> (i * i);
            o += (h - std::min (h, distance (p + n * h))) * w;
            w *= 0.6f;
        }
        return clamp01 (1.0f - 2.2f * o);
    }
    float shadow (V3 p, V3 l) const
    {
        float res = 1.0f, t = 0.02f;
        for (int i = 0; i < 64 && t < 4.0f; ++i)
        {
            const float h = object (p + l * t).d;
            if (h < 1.0e-4f)
                return 0.0f;
            res = std::min (res, 7.0f * h / t);
            t += std::clamp (h * 0.6f, 0.01f, 0.2f);
        }
        return clamp01 (res);
    }
};

const float tiltRad = KA::tiltDegrees * pi / 180.0f;

// A knob turned by `rotation` (radians, counter-clockwise); its shadow fades out halfExtent from its centre.
Scene knobScene (const Style& style, const Look& look, float rotation, bool withPanel, bool withPointer)
{
    const float c = std::cos (-rotation), s = std::sin (-rotation);
    const float wc = style.height * KA::centreHeight * std::sin (tiltRad);
    return { [&style, c, s, withPointer] (V3 p) {
                  Hit k = style.shape ({ c * p.x - s * p.y, s * p.x + c * p.y, p.z });
                  if (! withPointer && (k.part == paint || k.part == engraved))
                      k.part = k.part == paint ? body : cap;
                  return k;
              },
               [] (V3 p) { return Hit { p.z, panel }; }, look, withPanel, { -KA::halfExtent, KA::halfExtent, wc - KA::halfExtent, wc + KA::halfExtent },
             0.02f, 0.30f };
}
Frame knobFrame (const Style& style, float half)
{
    const float wc = style.height * KA::centreHeight * std::sin (tiltRad);
    return { -half, half, wc - half, wc + half };
}

// The keys, plates and screws are modelled in interface pixels over modelUnit (KnobArt.h).
constexpr float U = KA::modelUnit;

// A key in its cut-out, its cap `height` pixels over the panel. The picture: the key's outline keySize across,
// keyMargin around it (KnobArt.h).
struct KeyModel
{
    float a, b, corner, round, gap, well;
};
KeyModel keyModel()
{
    const float c = std::cos (tiltRad), s = std::sin (tiltRad);
    return { (0.5f * KA::keySize - KA::keyGap) / U, (KA::keySize - KA::keyGap * c - KA::keyUp * s) / (2.0f * c) / U, KA::keyCorner / U,
             KA::keyRound / U, KA::keyGap / U, KA::keyWell / U };
}
Frame keyFrame()
{
    const auto k = keyModel();
    const float c = std::cos (tiltRad), s = std::sin (tiltRad), m = KA::keyMargin / U;
    const float top = k.b * c + KA::keyUp / U * s, bottom = -(k.b + k.gap) * c;
    return { -(k.a + k.gap) - m, k.a + k.gap + m, bottom - m, top + m };
}
Scene keyScene (const Look& look, float height)
{
    const auto k = keyModel();
    const float h = height / U;
    const Frame f = keyFrame();
    return { [k, h] (V3 p) { return Hit { roundedSlab (p, k.a, k.b, k.corner, -k.well - 0.1f, h, k.round), keycap }; },
             [k] (V3 p) {
                 // The panel, cut out around the cap, and the cut-out's floor.
                 const float top = p.z, wall = -roundBox2 (p.x, p.y, k.a + k.gap, k.b + k.gap, k.corner + k.gap), floor = p.z + k.well;
                 const float cut = std::max (top, wall);
                 if (floor < cut)
                     return Hit { floor, hole };
                 return Hit { cut, wall > top ? hole : panel };
             },
             look, false, f, 0.01f, KA::keyMargin / U };
}

// A section plate on the desk: its top face plateSize across, plateMargin around it, its front face below.
struct PlateModel
{
    float a, b;
};
PlateModel plateModel() { return { 0.5f * KA::plateSize / U, 0.5f * KA::plateSize / std::cos (tiltRad) / U }; }
Frame plateFrame()
{
    const auto pm = plateModel();
    const float c = std::cos (tiltRad), s = std::sin (tiltRad), m = KA::plateMargin / U;
    const float top = pm.b * c + KA::plateThick / U * s + m;
    const float tall = (KA::plateSize + 2.0f * KA::plateMargin + KA::plateFrontRoom) / U;
    return { -pm.a - m, pm.a + m, top - tall, top };
}
Scene plateScene (const Look& look)
{
    const auto pm = plateModel();
    return { [pm] (V3 p) {
                const float corner = KA::plateCorner / U, top = KA::plateThick / U, round = KA::plateRound / U;
                const float d = roundedSlab (p, pm.a, pm.b, corner, -0.06f, top, round);
                // The rounded top edge is bare metal (machined through the coat); the top and the sides are coated.
                const bool edge = p.z > top - round && roundBox2 (p.x, p.y, pm.a, pm.b, corner) > -round;
                return Hit { d, edge ? bevel : plate };
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, plateFrame(), 0.02f, KA::plateMargin / U };
}

// A fader's cap on the panel: a block, its top dipped across, a line painted across the dip (the knobs' line colour).
Frame faderFrame()
{
    const float h = 0.5f * KA::faderPicture / U;
    return { -h, h, -h, h };
}
Scene faderScene (const Look& look)
{
    return { [] (V3 p) {
                const float hx = 0.5f * KA::faderWidth / U, hy = 0.5f * KA::faderDepth / U, top = KA::faderHeight / U;
                float d = roundedSlab (p, hx, hy, 0.28f, -0.05f, top, 0.16f);
                const float dipR = 1.4f, dipZ = top + dipR - 0.12f; // a shallow cylinder across x
                d = std::max (d, -(std::sqrt (p.y * p.y + (p.z - dipZ) * (p.z - dipZ)) - dipR));
                const bool line = std::abs (p.y) < 0.06f && p.z > top - 0.2f && std::abs (p.x) < hx - 0.2f;
                return Hit { d, line ? paint : body };
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, faderFrame(), 0.02f, 0.25f };
}

// A hex socket screw on a plate, turned by `rotation`; the picture centred on its axis at the plate's surface.
Frame screwFrame()
{
    const float h = 0.5f * KA::screwPicture / U;
    return { -h, h, -h, h };
}
Scene screwScene (const Look& look, float rotation)
{
    const float c = std::cos (-rotation), s = std::sin (-rotation);
    return { [c, s] (V3 p) {
                const float x = c * p.x - s * p.y, y = s * p.x + c * p.y;
                const float r = std::sqrt (x * x + y * y);
                float d = cylinder (r, p.z, KA::screwRadius / U, -0.05f, 0.15f, 0.10f); // a pan head
                d = std::max (d, -std::max (hex2 (x, y, 0.105f), 0.07f - p.z));        // its socket
                return Hit { d, screw };
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, screwFrame(), 0.01f, 0.18f };
}

// A picture centred on its subject's axis on the panel, `picture` interface pixels across (square) or w x h.
Frame centredFrame (float w, float h) { return { -0.5f * w / U, 0.5f * w / U, -0.5f * h / U, 0.5f * h / U }; }

// A cut-out in the panel (its walls and floor are the hole's dark) round a shape whose distance in the plane is `plan`.
Hit cutOut (V3 p, float plan, float depth)
{
    const float wall = -plan, cut = std::max (p.z, wall), floor = p.z + depth;
    if (floor < cut)
        return { floor, hole };
    return { cut, wall > p.z ? hole : panel };
}

// A wheel in its slot (KnobArt.h), its grip turned by `turn` radians (toward the back over its top).
Scene wheelScene (const Look& look, float turn)
{
    return { [turn] (V3 p) {
                const float R = KA::wheelRadius / U, axis = (KA::wheelRise - KA::wheelRadius) / U;
                const float py = p.y, pz = p.z - axis;
                const float rho = std::sqrt (py * py + pz * pz), th = std::atan2 (py, pz);
                const float rib = 0.05f * knurl (th - turn, KA::wheelRibs, 0.55f) * smoothstep (0.5f * KA::wheelWidth / U - 0.05f, 0.5f * KA::wheelWidth / U - 0.25f, std::abs (p.x));
                return Hit { roundBox2 (p.x, rho + rib - 0.5f * R, 0.5f * KA::wheelWidth / U, 0.5f * R, KA::wheelEdge / U), rubber };
            },
             [] (V3 p) {
                 return cutOut (p, roundBox2 (p.x, p.y, 0.5f * KA::wheelSlotW / U, 0.5f * KA::wheelSlotH / U, KA::wheelSlotCorner / U), KA::wheelSlotDepth / U);
             },
             look, false, centredFrame (KA::wheelPictureW, KA::wheelPictureH), 0.01f, 0.25f };
}

// A long bar along y from its front (y 0) backward, its cross-section across x and z a rounded box, its front edges
// rounded: half width hx, from z0 to z1.
float bar (V3 p, float hx, float z0, float z1, float round, float frontRound)
{
    const float a = roundBox2 (p.x, p.z - 0.5f * (z0 + z1), hx, 0.5f * (z1 - z0), round) + frontRound, b = -p.y + frontRound;
    return std::sqrt (std::max (a, 0.0f) * std::max (a, 0.0f) + std::max (b, 0.0f) * std::max (b, 0.0f)) + std::min (std::max (a, b), 0.0f) - frontRound;
}

// A white key of the keyboard (KnobArt.h), up or held down, between its neighbours (up); the keybed under them.
Frame whiteFrame()
{
    const float w0 = -(KA::whiteThick / U) * std::sin (tiltRad) - 0.12f;
    return { -0.5f * KA::whitePitch / U, 0.5f * KA::whitePitch / U, w0, w0 + KA::whitePictureH / U };
}
Scene whiteScene (const Look& look, bool down)
{
    return { [down] (V3 p) {
                const float hx = 0.5f * (KA::whitePitch - KA::whiteGap) / U, thick = KA::whiteThick / U, pitch = KA::whitePitch / U;
                const float drop = down ? KA::whiteDrop / U : 0.0f;
                const auto key = [&] (float x, float top) {
                    return bar ({ p.x - x, p.y, p.z }, hx, top - thick, top, KA::whiteRound / U, KA::whiteFrontRound / U);
                };
                return Hit { std::min (key (0.0f, -drop), std::min (key (-pitch, 0.0f), key (pitch, 0.0f))), ivory };
            },
             [] (V3 p) { return Hit { p.z + KA::whiteThick / U + 0.35f, hole }; }, look, false, whiteFrame(), 0.01f, 0.2f };
}

// A black key standing on the white keys (KnobArt.h): tapered sides, its front sloping back, its edges rounded; up or
// held down. Its shadow falls on the white keys' tops (the sprite's panel).
Frame blackFrame()
{
    const float hx = 0.5f * KA::blackWidth / U + KA::blackMargin / U, w0 = -KA::blackMargin / U;
    return { -hx, hx, w0, w0 + KA::blackPictureH / U };
}
Scene blackScene (const Look& look, bool down)
{
    return { [down] (V3 p) {
                const float rise = (KA::blackRise - (down ? KA::blackDrop : 0.0f)) / U, r = KA::blackRound / U;
                const float t = clamp01 (p.z / rise);
                const float halfAt = 0.5f * (KA::blackWidth + (KA::blackTop - KA::blackWidth) * t) / U;
                const float side = std::abs (p.x) - halfAt + r, front = (KA::blackSlope / U * t - p.y) * 0.95f + r, top = p.z - rise + r;
                const float q = std::max (std::max (side, front), top);
                const float d = std::sqrt (std::max (side, 0.0f) * std::max (side, 0.0f) + std::max (front, 0.0f) * std::max (front, 0.0f) + std::max (top, 0.0f) * std::max (top, 0.0f))
                                + std::min (q, 0.0f) - r;
                return Hit { d, ebony };
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, blackFrame(), 0.01f, KA::blackMargin / U };
}

// An LED: a turned bezel with a bore, a dome lens in it.
Scene ledScene (const Look& look)
{
    return { [] (V3 p) {
                const float r = std::sqrt (p.x * p.x + p.y * p.y);
                const float top = KA::ledBezelTop / U, a = KA::ledLens / U, h = KA::ledDome / U;
                float bezel = cylinder (r, p.z, KA::ledBezel / U, -0.05f, top, 0.04f);
                bezel = std::max (bezel, -(r - a - 0.03f));
                const float R = (a * a + h * h) / (2.0f * h), cz = top + h - R;
                const float dome = std::max (std::sqrt (r * r + (p.z - cz) * (p.z - cz)) - R, -p.z);
                return closer (Hit { bezel, cap }, Hit { std::max (dome, r - a), lens });
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, centredFrame (KA::ledPicture, KA::ledPicture), 0.01f, 0.15f };
}

// A matrix amount's cap: a small block across its groove, its top crowned along a ridge with a painted line.
Scene sliderScene (const Look& look)
{
    return { [] (V3 p) {
                const float hx = 0.5f * KA::sliderLength / U, hy = 0.5f * KA::sliderAcross / U, top = KA::sliderHeight / U;
                float d = roundedSlab (p, hx, hy, 0.12f, -0.05f, top, 0.1f);
                const float crownR = 1.1f, crownZ = top - crownR + 0.02f; // a cylinder along y rounds the top across x
                d = std::max (d, std::sqrt (p.x * p.x + (p.z - crownZ) * (p.z - crownZ)) - crownR);
                const bool line = std::abs (p.x) < 0.07f && p.z > top - 0.12f && std::abs (p.y) < hy - 0.18f;
                return Hit { d, line ? paint : body };
            },
             [] (V3 p) { return Hit { p.z, panel }; }, look, false, centredFrame (KA::sliderPicture, KA::sliderPicture), 0.02f, 0.25f };
}

// The case's cheeks (KnobArt.h), in canvas pixels over modelUnit: x across the canvas from its left edge, y along the
// instrument (the canvas row at the panel's height is -y cos(tilt)), z up from the panel. The left cheek's profile
// across and up is the same all along it; the right cheek is its mirror image, lit by the same studio.
struct CheekModel
{
    float outer, inner, top, bottom; // x of its outer and inner walls, z of its top and of its foot (under the deck)
};
CheekModel cheekModel()
{
    return { (KA::cheekFoot - KA::cheekTop) / U, KA::cheekFoot / U, KA::cheekRise / U, -(KA::stepDrop + 30.0f) / U };
}
// The profile: a rectangle across and up, its top edges rounded (each its own radius), its foot square.
float cheekProfile (float x, float z, const CheekModel& m)
{
    const float px = x - 0.5f * (m.outer + m.inner), pz = z - 0.5f * (m.top + m.bottom);
    const float hx = 0.5f * (m.inner - m.outer), hz = 0.5f * (m.top - m.bottom);
    const float r = pz > 0.0f ? (px > 0.0f ? KA::cheekRoundInner : KA::cheekRoundOuter) / U : 0.0f;
    const float qx = std::abs (px) - hx + r, qz = std::abs (pz) - hz + r;
    return std::min (std::max (qx, qz), 0.0f) + std::sqrt (std::max (qx, 0.0f) * std::max (qx, 0.0f) + std::max (qz, 0.0f) * std::max (qz, 0.0f)) - r;
}
// The picture's area: cheekPicture across from the canvas's edge, the canvas's height.
Frame cheekFrame (bool right)
{
    const float w = KA::cheekPicture / U, all = KA::caseWidth / U;
    return { right ? all - w : 0.0f, right ? all : w, -KA::caseHeight / U, 0.0f };
}
Scene cheekScene (const Look& look, bool right)
{
    const auto m = cheekModel();
    const float all = KA::caseWidth / U, c = std::cos (tiltRad), s = std::sin (tiltRad);
    // Where each level's front edge stands (y at its own height: the canvas row is -(y cos + z sin)).
    const float backY = -(KA::backRow + s * KA::backRise) / (c * U), rise = KA::backRise / U;
    const float stepY = -KA::stepRow / (c * U), drop = KA::stepDrop / U;
    // The shadow on the deck fades out toward the picture's inner edge only (the cheek runs on past its top and bottom).
    auto fade = cheekFrame (right);
    (right ? fade.u1 : fade.u0) = right ? 1.0e6f : -1.0e6f;
    fade.w0 = -1.0e6f;
    fade.w1 = 1.0e6f;
    return { [m, right, all] (V3 p) {
                const float x = right ? all - p.x : p.x;
                const float edge = 1.25f * KA::cheekRoundInner / U;
                return Hit { cheekProfile (x, p.z, m), p.z > m.top - edge && x > m.inner - edge ? cheekTrim : cheekBody };
            },
             // The back rail, backRise over the panel; the panel down to its front edge; the strip's deck, stepDrop lower.
             // Nothing beyond the cheek's outer wall (the room round the instrument: the interface paints it).
             [backY, rise, stepY, drop, m, right, all] (V3 p) {
                 const float back = std::max (p.z - rise, backY - p.y), panelTop = std::max (p.z, stepY - p.y);
                 const float levels = std::min (std::min (back, panelTop), p.z + drop);
                 return Hit { std::max (levels, m.outer - (right ? all - p.x : p.x)), panel };
             },
             look, false, fade, 0.02f, 0.6f };
}

float hash1 (float n)
{
    const float s = std::sin (n * 127.1f) * 43758.5453f;
    return s - std::floor (s);
}
// Walnut as a board's edge shows it: growth rings round an axis along the board (beside it, near its top), so the top
// face shows fine lines along its length. The colour depends on the position across and up only: a cheek's picture
// is the same all along it. x, z in canvas pixels.
V3 walnut (const Look& look, float x, float z)
{
    const float ax = x + 46.0f, az = z - 18.0f;
    float r = std::sqrt (ax * ax + az * az);
    r += 1.6f * std::sin (0.07f * z + 0.9f) + 0.9f * std::sin (0.23f * x + 0.31f * z); // the rings wander
    const float ring = r / 4.6f;
    const float phase = ring - std::floor (ring), n = hash1 (std::floor (ring));
    // Each ring's latewood: a darker band at its end, of its own width.
    const float late = smoothstep (0.50f + 0.30f * n, 0.90f, phase) * (1.0f - smoothstep (0.93f, 1.0f, phase));
    // Pores: fine dark lines along the board.
    const float pores = 0.25f * smoothstep (0.75f, 1.0f, hash1 (std::floor (r * 2.7f) + 3.0f));
    const V3 c = mix (look.earlywood, look.latewood, clamp01 (late * (0.65f + 0.35f * n) + pores));
    return c * (0.88f + 0.24f * hash1 (std::floor (ring) * 7.13f + 1.0f)); // some rings lighter, some darker
}

// A matt mineral (a solid surface): fine flecks, darker and lighter, over a faint cloud. p in canvas pixels.
V3 mineral (V3 colour, V3 p)
{
    const float n = hash1 (std::floor (p.x * 1.1f) * 17.0f + std::floor (p.y * 1.1f) * 131.0f + std::floor (p.z * 1.1f) * 1013.0f);
    const float cloud = 0.97f + 0.03f * std::sin (0.031f * p.y + 0.7f) * std::sin (0.11f * p.x + 0.05f * p.z);
    const float fleck = n > 0.965f ? 0.55f : n < 0.03f ? 1.08f : 1.0f;
    return colour * (cloud * fleck);
}

// The studio: a big soft box above left, a strip light to the right, a dim room, the panel's colour below.
const V3 keyDir = normalise ({ -0.50f, 0.42f, 0.76f });
const V3 fillDir = normalise ({ 0.80f, -0.10f, 0.58f });
const V3 rimDir = normalise ({ 0.15f, 0.95f, 0.30f });
// The shadow the knob casts on the panel: from a light higher than the key, so it stays close to the knob.
const V3 castDir = normalise ({ -0.30f, 0.26f, 0.92f });

V3 environment (V3 r, float rough, V3 panelColour, float spread = 1.0f)
{
    const float box = smoothstep (1.0f - (0.20f + 0.55f * rough) * spread, 0.985f, dot (r, keyDir));
    const float strip = smoothstep (1.0f - (0.10f + 0.45f * rough) * spread, 0.99f, dot (r, fillDir));
    const float rim = smoothstep (1.0f - (0.12f + 0.4f * rough) * spread, 0.99f, dot (r, rimDir));
    const float room = 0.05f + 0.10f * clamp01 (r.z);
    V3 e = V3 { 1.0f, 1.0f, 1.0f } * (room + 2.0f * box + 0.6f * strip + 0.45f * rim);
    if (r.z < 0.05f)
        e = mix (e, panelColour * 1.6f, smoothstep (0.05f, -0.25f, r.z));
    return e;
}

V3 shadeSurface (const Look& look, V3 p, V3 n, V3 view, const Material& m, float ao, float keyShadow)
{
    const V3 panelColour = look.panelTop;
    const float nv = std::max (1.0e-3f, dot (n, view));
    const V3 f0 = m.metal > 0.5f ? m.colour : V3 { m.f0, m.f0, m.f0 };
    const float fres = std::pow (1.0f - nv, 5.0f);
    const V3 fresnel = f0 + (V3 { 1.0f, 1.0f, 1.0f } - f0) * fres;

    // The turning's direction (around the axis) for spun metal.
    const float rp = std::sqrt (p.x * p.x + p.y * p.y);
    V3 along = m.brushedY ? V3 { 0.0f, 1.0f, 0.0f } : rp > 1.0e-4f ? V3 { -p.y / rp, p.x / rp, 0.0f } : V3 { 1.0f, 0.0f, 0.0f };
    along = normalise (along - n * dot (along, n));
    const V3 across = cross (n, along);

    struct Light
    {
        V3 dir;
        float power;
        float shadow;
    };
    const Light lights[3] { { keyDir, 2.2f, keyShadow }, { fillDir, 0.55f, 1.0f }, { rimDir, 0.7f, 1.0f } };
    V3 diffuse { 0.0f, 0.0f, 0.0f }, specular { 0.0f, 0.0f, 0.0f };
    const float a = std::max (0.02f, m.rough * m.rough);
    for (const auto& l : lights)
    {
        const float nl = dot (n, l.dir);
        if (nl <= 0.0f)
            continue;
        diffuse = diffuse + V3 { 1.0f, 1.0f, 1.0f } * (nl * l.power * l.shadow);
        const V3 h = normalise (l.dir + view);
        const float nh = std::max (1.0e-3f, dot (n, h));
        float spec = 0.0f;
        if (m.spun)
        {
            // Ward: narrow along the turning, wide across it (the bright streaks of turned metal).
            const float ax = 0.06f, ay = 0.45f;
            const float ht = dot (h, along) / ax, hb = dot (h, across) / ay;
            spec = std::exp (-(ht * ht + hb * hb) / (nh * nh)) / (4.0f * pi * ax * ay * std::sqrt (nl * nv));
        }
        else
        {
            // GGX.
            const float d = a * a / (pi * std::pow (nh * nh * (a * a - 1.0f) + 1.0f, 2.0f));
            const float k = a * 0.5f;
            const float g = (nl / (nl * (1.0f - k) + k)) * (nv / (nv * (1.0f - k) + k));
            spec = d * g / (4.0f * nl * nv);
        }
        specular = specular + fresnel * (spec * nl * l.power * l.shadow * m.sheen);
    }
    const V3 r = reflect (view * -1.0f, n);
    float roughEnv = m.rough;
    if (m.spun) // the reflection smeared across the turning
        roughEnv = std::max (m.rough, 0.25f + 0.35f * std::abs (dot (r, across)));
    const V3 env = environment (r, roughEnv, panelColour, m.box) * ((0.35f + 0.65f * ao) * m.sheen);
    const V3 ambient = V3 { 0.06f, 0.065f, 0.075f } * ao + panelColour * (0.6f * clamp01 (-n.z + 0.3f));
    const V3 base = m.metal > 0.5f ? V3 {} : m.colour * (diffuse * (1.0f / pi) + ambient);
    const V3 room = m.colour * (m.bounce * std::abs (n.x) * ao);
    return base + room + specular + fresnel * env * (m.metal > 0.5f ? 1.0f : 0.9f);
}

struct Sample
{
    V3 colour;
    float alpha;
};

Sample trace (const Scene& sc, V3 origin, V3 dir)
{
    float t = 0.0f;
    for (int i = 0; i < 260 && t < 30.0f; ++i)
    {
        const V3 p = origin + dir * t;
        const Hit h = sc.map (p);
        if (h.d < 4.0e-4f)
        {
            const V3 n = h.part == panel ? V3 { 0.0f, 0.0f, 1.0f } : sc.normal (p);
            const V3 view = dir * -1.0f;
            const V3 q = p + n * 2.0e-3f;
            const float ao = sc.occlusion (q, n);
            const float keyShadow = sc.shadow (q, h.part == panel ? castDir : keyDir);
            if (h.part == hole)
                return { sc.look.hole * (0.25f + 0.75f * ao), 1.0f };
            if (h.part == panel)
            {
                float shade = (0.35f + 0.65f * keyShadow) * (0.45f + 0.55f * ao);
                // Fading out before the picture's edge (a sprite has no hard border).
                const float w = p.y * std::cos (tiltRad) + p.z * std::sin (tiltRad);
                const auto& f = sc.fadeFrame;
                const float edge = std::min (std::min (p.x - f.u0, f.u1 - p.x), std::min (w - f.w0, f.w1 - w));
                shade = 1.0f - (1.0f - shade) * smoothstep (sc.fadeFrom, sc.fadeTo, edge);
                if (! sc.withPanel)
                    return { {}, clamp01 (1.0f - shade) * 0.85f };
                // The printed scale: eleven ticks and a ring, under the knob's shadow.
                const float r = std::sqrt (p.x * p.x + p.y * p.y);
                float ink = 0.0f;
                if (r > 1.13f && r < 1.25f)
                {
                    const float ang = std::atan2 (p.x, p.y); // 0 up, clockwise
                    for (int k = 0; k <= 10; ++k)
                    {
                        const float a = (-135.0f + 27.0f * static_cast<float> (k)) * pi / 180.0f;
                        const float da = std::abs (std::remainder (ang - a, 2.0f * pi)) * r;
                        ink = std::max (ink, smoothstep (0.022f, 0.012f, da) * (k % 5 == 0 ? 1.0f : smoothstep (1.21f, 1.19f, r)));
                    }
                }
                const V3 c = mix (sc.look.panelTop, sc.look.panelPrint, ink);
                const float lit = 0.55f + 0.45f * clamp01 (dot (n, keyDir));
                return { c * (lit * shade * 1.4f), 1.0f };
            }
            Material m = h.part == cap                                  ? sc.look.cap
                         : h.part == paint                              ? sc.look.paint
                         : h.part == engraved                           ? sc.look.engraving
                         : h.part == keycap                             ? sc.look.key
                         : h.part == plate                              ? sc.look.plate
                         : h.part == bevel                              ? sc.look.bevel
                         : h.part == screw                              ? sc.look.screw
                         : h.part == rubber                             ? sc.look.grip
                         : h.part == ivory                              ? sc.look.white
                         : h.part == ebony                              ? sc.look.black
                         : h.part == lens                               ? sc.look.glass
                         : h.part == cheekTrim && sc.look.trimmed       ? sc.look.trim
                         : h.part == cheekBody || h.part == cheekTrim   ? sc.look.cheek
                                                                        : sc.look.body;
            if (h.part == cheekBody && sc.look.speckled)
                m.colour = mineral (m.colour, p * U);
            if ((h.part == cheekBody || h.part == cheekTrim) && sc.look.walnut)
            {
                // The grain by the board's own position: the right cheek is the left one's mirror image.
                const float x = p.x * U, all = KA::caseWidth;
                m.colour = walnut (sc.look, x > 0.5f * all ? all - x : x, p.z * U);
            }
            return { shadeSurface (sc.look, p, n, view, m, ao, 0.25f + 0.75f * keyShadow), 1.0f };
        }
        t += h.d * 0.45f;
    }
    return { {}, 0.0f };
}

float toSrgb (float v)
{
    // A gentle shoulder, then the display's curve.
    v = v / (1.0f + 0.35f * v);
    return std::pow (clamp01 (v), 1.0f / 2.2f);
}

// A picture of a scene seen from above and in front (tilted by tiltDegrees): the frame's area, width x height pixels,
// RGBA (straight alpha). With a lean (the case's cheeks, KnobArt.h; by the row's w), the view is oblique: a point z
// over the panel shows lean z to the left of where it stands (lean < 0: to the right); the rows are the same.
std::vector<std::uint8_t> renderScene (const Scene& sc, const Frame& frame, int width, int height, const std::function<float (float w)>& lean = {})
{
    const V3 straight { 0.0f, std::sin (tiltRad), -std::cos (tiltRad) };
    const V3 axisX { 1.0f, 0.0f, 0.0f }, axisY { 0.0f, std::cos (tiltRad), std::sin (tiltRad) };
    constexpr int ss = 4; // samples per pixel, each way
    std::vector<std::uint8_t> out (static_cast<size_t> (width * height * 4));
    const auto row = [&] (int y) {
        for (int x = 0; x < width; ++x)
        {
            V3 sum {};
            float alpha = 0.0f;
            for (int sy = 0; sy < ss; ++sy)
                for (int sx = 0; sx < ss; ++sx)
                {
                    const float u = frame.u0 + (frame.u1 - frame.u0) * (static_cast<float> (x) + (static_cast<float> (sx) + 0.5f) / ss) / static_cast<float> (width);
                    const float w = frame.w1 - (frame.w1 - frame.w0) * (static_cast<float> (y) + (static_cast<float> (sy) + 0.5f) / ss) / static_cast<float> (height);
                    // Oblique: the ray through the panel's point (u, w / cos), along the leaning direction.
                    const float l = lean ? lean (w) : 0.0f;
                    const V3 dir = lean ? normalise ({ -l * std::cos (tiltRad), std::sin (tiltRad), -std::cos (tiltRad) }) : straight;
                    const V3 origin = lean ? V3 { u, w / std::cos (tiltRad), 0.0f } - dir * 8.0f : axisX * u + axisY * w - dir * 8.0f;
                    const Sample s = trace (sc, origin, dir);
                    sum = sum + V3 { toSrgb (s.colour.x), toSrgb (s.colour.y), toSrgb (s.colour.z) } * s.alpha;
                    alpha += s.alpha;
                }
            const auto i = static_cast<size_t> ((y * width + x) * 4);
            const float a = alpha / (ss * ss);
            const V3 c = alpha > 0.0f ? sum * (1.0f / alpha) : V3 {};
            out[i + 0] = static_cast<std::uint8_t> (std::lround (clamp01 (c.x) * 255.0f));
            out[i + 1] = static_cast<std::uint8_t> (std::lround (clamp01 (c.y) * 255.0f));
            out[i + 2] = static_cast<std::uint8_t> (std::lround (clamp01 (c.z) * 255.0f));
            out[i + 3] = static_cast<std::uint8_t> (std::lround (clamp01 (a) * 255.0f));
        }
    };
    const unsigned threads = std::max (1u, std::thread::hardware_concurrency());
    std::vector<std::thread> pool;
    for (unsigned k = 0; k < threads; ++k)
        pool.emplace_back ([&, k] {
            for (int y = static_cast<int> (k); y < height; y += static_cast<int> (threads))
                row (y);
        });
    for (auto& th : pool)
        th.join();
    return out;
}

// One knob tile: size x size pixels, `half` units each way from the knob's centre.
std::vector<std::uint8_t> render (const Style& style, const Look& look, float rotation, int size, bool withPanel, bool withPointer, float half)
{
    return renderScene (knobScene (style, look, rotation, withPanel, withPointer), knobFrame (style, half), size, size);
}

//==============================================================================
bool writePng (const juce::File& file, int w, int h, const std::vector<std::uint8_t>& rgba)
{
    juce::Image image (juce::Image::ARGB, w, h, true);
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto i = static_cast<size_t> ((y * w + x) * 4);
            image.setPixelAt (x, y, juce::Colour (rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]));
        }
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
}

// The colour a line of this material shows on a flat top, as the tracer shades it (sRGB).
V3 flatTop (const Look& look, const Material& m, float z)
{
    const V3 view = V3 { 0.0f, -std::sin (tiltRad), std::cos (tiltRad) };
    return shadeSurface (look, { 0.3f, 0.3f, z }, { 0.0f, 0.0f, 1.0f }, view, m, 1.0f, 1.0f);
}
std::uint32_t flatTopColour (const Style& style, const Look& look, const Material& m)
{
    const V3 c = flatTop (look, m, style.height);
    const auto byte = [] (float v) { return static_cast<std::uint32_t> (std::lround (toSrgb (v) * 255.0f)); };
    return 0xff000000u | (byte (c.x) << 16) | (byte (c.y) << 8) | byte (c.z);
}

std::uint32_t flatTopOf (const Look& look, const Material& m)
{
    const V3 c = flatTop (look, m, 0.0f);
    const auto byte = [] (float v) { return static_cast<std::uint32_t> (std::lround (toSrgb (v) * 255.0f)); };
    return 0xff000000u | (byte (c.x) << 16) | (byte (c.y) << 8) | byte (c.z);
}

// A coat whose flat top shades to the given colour (sRGB): its colour found channel by channel. The studio was set for
// dark panels: a white coat under it tops out near grey (cb), so a coat may reflect up to 2.5 of its light (WHITE's
// keys, plates and knob bodies: the studio's exposure for a white instrument, on those coats only).
Material fitted (Material m, std::uint32_t target, const Look& look)
{
    const float want[3] { static_cast<float> ((target >> 16) & 255u) / 255.0f, static_cast<float> ((target >> 8) & 255u) / 255.0f,
                          static_cast<float> (target & 255u) / 255.0f };
    float* channel[3] { &m.colour.x, &m.colour.y, &m.colour.z };
    for (int c = 0; c < 3; ++c)
    {
        float lo = 0.0f, hi = 2.5f;
        for (int i = 0; i < 40; ++i)
        {
            *channel[c] = 0.5f * (lo + hi);
            const V3 shade = flatTop (look, m, 0.0f);
            const float got = toSrgb (c == 0 ? shade.x : c == 1 ? shade.y : shade.z);
            (got < want[c] ? lo : hi) = *channel[c];
        }
    }
    return m;
}

// The keys, plates and screws of each theme (KnobArt.h): the keys' and plates' flat tops shade to the theme's key
// and section colours (plugin/spatial/Look.cpp: keyTop, slabTop). The plates' edges show the metal of the
// knobs' tops; the screws are aluminium (WHITE), steel (DARK) and violet steel (NEON); the cut-outs dark.
std::vector<Look> withParts (std::vector<Look> all)
{
    const struct
    {
        std::uint32_t key, plate, screw, hole;
    } parts[3] { { 0xffffffff, 0xffffffff, 0xc8cdd5, 0x2a2e35 }, { 0xff2d323c, 0xff20242d, 0x7d8698, 0x03050a }, { 0xff292546, 0xff15132c, 0x6e68a0, 0x020108 } };
    for (size_t i = 0; i < all.size() && i < 3; ++i)
    {
        // WHITE's knob bodies: a white coat whose top shades to the theme's desk white (unfitted, a white coat reads grey).
        if (i == 0)
            all[i].body = fitted (all[i].body, 0xfff1f3f6, all[i]);
        all[i].key = fitted ({ {}, 0.0f, 0.26f, false, 1.0f, 0.05f, 0.35f }, parts[i].key, all[i]);
        all[i].plate = fitted ({ {}, 0.0f, 0.38f, false, 1.0f, 0.003f, 0.35f }, parts[i].plate, all[i]);
        all[i].bevel = { all[i].cap.colour * 0.55f, 1.0f, 0.30f, false }; // satin, darker than the knobs' polished tops
        std::printf ("%s flat tops: key %08x (want %08x), plate %08x (want %08x)\n", all[i].name, flatTopOf (all[i], all[i].key), parts[i].key,
                     flatTopOf (all[i], all[i].plate), parts[i].plate);
        all[i].screw = { rgb (parts[i].screw), 1.0f, 0.32f, false };
        all[i].hole = rgb (parts[i].hole);
    }
    return all;
}

// The case's candidate finishes (no wood: AUGUR's case is its own, not the reference instrument's). theme: ThemeId's
// order. A trim is the cheek's inner top edge, machined or anodised apart from the cheek.
struct CaseFinish
{
    const char* name;
    int theme;
    Material cheek, trim;
    bool trimmed, speckled;
};
std::vector<CaseFinish> caseFinishes()
{
    // Seen across from the window's edges, a cheek's flat top mirrors the soft box: a low sheen keeps it a sheen.
    const Material aluminium { rgb (0xc8cdd5), 1.0f, 0.24f, true, 0.8f, 0.04f, 1.0f, true };
    return {
        // WHITE: white lacquer with its edge machined to bare aluminium; bead-blasted aluminium brushed along its length;
        // a matt white mineral (a solid surface with fine flecks).
        { "WHITE LACQUER", 0, { rgb (0xe9ecf0), 0.0f, 0.20f, false, 0.18f, 0.05f, 0.5f, false, 0.45f }, aluminium, true, false },
        { "SATIN ALUMINIUM", 0, { rgb (0xc6cbd3), 1.0f, 0.38f, true, 0.32f, 0.04f, 0.6f, true, 0.8f }, {}, false, false },
        { "WHITE MINERAL", 0, { rgb (0xe3e2de), 0.0f, 0.62f, false, 0.12f, 0.03f, 0.5f, false, 0.5f }, {}, false, true },
        // DARK: graphite anodised aluminium brushed along its length, its edge polished; black soft-touch with an orange
        // anodised edge (the header's rule).
        { "GRAPHITE ALUMINIUM", 1, { rgb (0x2b2f36), 1.0f, 0.36f, true, 0.32f, 0.04f, 0.6f, true, 0.8f }, aluminium, true, false },
        { "BLACK, ORANGE EDGE", 1, { rgb (0x141619), 0.0f, 0.55f, false, 0.12f, 0.03f, 0.5f, false, 0.6f },
          { rgb (0xff8a3d), 1.0f, 0.28f, true, 0.8f, 0.04f, 1.0f, true }, true, false },
        // NEON: violet anodised aluminium, its edge polished; black glass with a magenta anodised edge.
        { "VIOLET ANODISED", 2, { rgb (0x2e2358), 1.0f, 0.34f, true, 0.34f, 0.04f, 0.6f, true, 0.8f },
          { rgb (0xd0d4e0), 1.0f, 0.15f, true, 0.8f, 0.04f, 1.0f, true }, true, false },
        { "BLACK GLASS, MAGENTA EDGE", 2, { rgb (0x0a0912), 0.0f, 0.08f, false, 0.15f, 0.05f, 0.5f, false, 0.5f },
          { rgb (0xff42d4), 1.0f, 0.26f, true, 0.8f, 0.04f, 1.0f, true }, true, false },
    };
}
Look withFinish (Look look, const CaseFinish& f)
{
    look.cheek = f.cheek;
    look.trim = f.trim;
    look.trimmed = f.trimmed;
    look.speckled = f.speckled;
    return look;
}

// The cheeks of each theme: the finish the user chose (until then the first candidate of each theme).
std::vector<Look> withCase (std::vector<Look> all)
{
    const auto finishes = caseFinishes();
    for (size_t i = 0; i < all.size(); ++i)
        for (const auto& f : finishes)
            if (f.theme == static_cast<int> (i))
            {
                all[i] = withFinish (all[i], f);
                break;
            }
    return all;
}

// A theme's cheeks: the left one, then the right, each cheekPicture across and the canvas's height, the lean of the
// view growing down it (KnobArt.h); `ps` picture pixels per canvas pixel. RGBA, 2w x h.
std::vector<std::uint8_t> renderCheeks (const Look& look, int ps, int& w, int& h)
{
    w = static_cast<int> (std::lround (KA::cheekPicture * static_cast<float> (ps)));
    h = static_cast<int> (std::lround (KA::caseHeight * static_cast<float> (ps)));
    std::vector<std::uint8_t> both (static_cast<size_t> (2 * w * h * 4));
    for (int side = 0; side < 2; ++side)
    {
        const bool right = side == 1;
        const float sign = right ? -1.0f : 1.0f; // the right cheek seen from its left
        const auto img = renderScene (cheekScene (look, right), cheekFrame (right), w, h, [sign] (float rowW) { return sign * KA::caseLeanAt (-rowW * U); });
        for (int y = 0; y < h; ++y)
            std::memcpy (&both[static_cast<size_t> ((y * 2 * w + side * w) * 4)], &img[static_cast<size_t> (y * w * 4)], static_cast<size_t> (w * 4));
    }
    return both;
}

bool writeCase (const juce::File& dir, const Look& look)
{
    int w = 0, h = 0;
    const auto both = renderCheeks (look, KA::pictureScale, w, h);
    if (! writePng (dir.getChildFile ("cheek_" + juce::String (look.name).toLowerCase() + ".png"), 2 * w, h, both))
        return false;
    std::printf ("%s: cheeks %d x %d\n", look.name, 2 * w, h);
    return true;
}

juce::Image toImage (const std::vector<std::uint8_t>& rgba, int w, int h)
{
    juce::Image image (juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
    for (int y = 0; y < h; ++y)
        for (int x = 0; x < w; ++x)
        {
            const auto i = static_cast<size_t> ((y * w + x) * 4);
            image.setPixelAt (x, y, juce::Colour (rgba[i], rgba[i + 1], rgba[i + 2], rgba[i + 3]));
        }
    return image;
}
bool savePng (const juce::File& file, const juce::Image& image)
{
    file.deleteFile();
    juce::FileOutputStream out (file);
    return out.openedOk() && juce::PNGImageFormat().writeImageToStream (image, out);
}

// Each candidate finish's cheeks laid on a snapshot of its theme (1536 x 1024, the interface at 1x): the whole window,
// and a board of every candidate's left edge side by side, named.
bool writeCaseCandidates (const juce::File& dir, const std::vector<Look>& themes, const juce::StringArray& snapshots)
{
    const auto finishes = caseFinishes();
    for (int t = 0; t < 3; ++t)
    {
        const auto shot = juce::ImageFileFormat::loadFrom (juce::File (snapshots[t])).convertedToFormat (juce::Image::ARGB);
        if (! shot.isValid())
        {
            std::printf ("no snapshot: %s\n", snapshots[t].toRawUTF8());
            return false;
        }
        std::vector<juce::Image> windows;
        std::vector<juce::String> names;
        for (const auto& f : finishes)
        {
            if (f.theme != t)
                continue;
            int w = 0, h = 0;
            const auto rgba = renderCheeks (withFinish (themes[static_cast<size_t> (t)], f), 1, w, h); // (sets w and h first)
            const auto both = toImage (rgba, 2 * w, h);
            juce::Image window = shot.createCopy();
            {
                juce::Graphics g (window);
                g.drawImage (both, 0, 0, w, h, 0, 0, w, h);
                g.drawImage (both, window.getWidth() - w, 0, w, h, w, 0, w, h);
            }
            const auto stem = juce::String ("case_") + KA::themeNames[t] + "_" + juce::String (names.size() + 1);
            if (! savePng (dir.getChildFile (stem + ".png"), window))
                return false;
            std::printf ("%s: %s\n", stem.toRawUTF8(), f.name);
            windows.push_back (window);
            names.push_back (f.name);
        }
        // The board: for each candidate, the window's left 480 pixels (the left cheek, the header, the panel and the
        // strip), a gap between, its name on top.
        const int edge = 480, gap = 24, top = 40, n = static_cast<int> (windows.size());
        juce::Image board (juce::Image::ARGB, n * edge + (n - 1) * gap, shot.getHeight() + top, true);
        {
            juce::Graphics g (board);
            g.fillAll (juce::Colour (0xff808080));
            for (int k = 0; k < n; ++k)
            {
                const int x0 = k * (edge + gap);
                g.drawImage (windows[static_cast<size_t> (k)], x0, top, edge, shot.getHeight(), 0, 0, edge, shot.getHeight());
                g.setColour (juce::Colours::white);
                g.setFont (juce::FontOptions (22.0f, juce::Font::bold));
                g.drawText (juce::String (k + 1) + "  " + names[static_cast<size_t> (k)], x0, 0, edge, top, juce::Justification::centred);
            }
        }
        if (! savePng (dir.getChildFile (juce::String ("case_board_") + KA::themeNames[t] + ".png"), board))
            return false;
    }
    return true;
}

// The picture of the key (up, then pressed down), the plate and the screw's turns of a theme.
bool writeParts (const juce::File& dir, const Look& look)
{
    const juce::String theme = juce::String (look.name).toLowerCase();
    const int ps = KA::pictureScale;
    {
        const int side = static_cast<int> (std::lround ((KA::keySize + 2.0f * KA::keyMargin) * static_cast<float> (ps)));
        std::vector<std::uint8_t> both (static_cast<size_t> (2 * side * side * 4));
        for (int k = 0; k < 2; ++k)
        {
            const auto img = renderScene (keyScene (look, k == 0 ? KA::keyUp : KA::keyDown), keyFrame(), side, side);
            for (int y = 0; y < side; ++y)
                std::memcpy (&both[static_cast<size_t> ((y * 2 * side + k * side) * 4)], &img[static_cast<size_t> (y * side * 4)], static_cast<size_t> (side * 4));
        }
        if (! writePng (dir.getChildFile ("key_" + theme + ".png"), 2 * side, side, both))
            return false;
    }
    {
        const int w = static_cast<int> (std::lround ((KA::plateSize + 2.0f * KA::plateMargin) * static_cast<float> (ps)));
        const int h = static_cast<int> (std::lround ((KA::plateSize + 2.0f * KA::plateMargin + KA::plateFrontRoom) * static_cast<float> (ps)));
        if (! writePng (dir.getChildFile ("plate_" + theme + ".png"), w, h, renderScene (plateScene (look), plateFrame(), w, h)))
            return false;
    }
    {
        const int side = static_cast<int> (std::lround (KA::screwPicture * static_cast<float> (ps)));
        std::vector<std::uint8_t> strip (static_cast<size_t> (KA::screwFrames * side * side * 4));
        for (int f = 0; f < KA::screwFrames; ++f)
        {
            const float turn = pi / 3.0f * static_cast<float> (f) / static_cast<float> (KA::screwFrames) + 0.2f;
            const auto img = renderScene (screwScene (look, turn), screwFrame(), side, side);
            for (int y = 0; y < side; ++y)
                std::memcpy (&strip[static_cast<size_t> ((y * KA::screwFrames * side + f * side) * 4)], &img[static_cast<size_t> (y * side * 4)],
                             static_cast<size_t> (side * 4));
        }
        if (! writePng (dir.getChildFile ("screw_" + theme + ".png"), KA::screwFrames * side, side, strip))
            return false;
    }
    {
        const int side = static_cast<int> (std::lround (KA::faderPicture * static_cast<float> (ps)));
        if (! writePng (dir.getChildFile ("fader_" + theme + ".png"), side, side, renderScene (faderScene (look), faderFrame(), side, side)))
            return false;
    }
    std::printf ("%s: key, plate, screw, fader\n", look.name);
    return true;
}
// The rest of the hardware of each theme. The wheels are rubber; the keyboard's white keys' flat tops shade to the
// colour of the theme's keys (plugin/spatial/Look.cpp: keyTop), the black keys are gloss black (WHITE: graphite); the
// LEDs' lenses dark glass.
std::vector<Look> withHardware (std::vector<Look> all)
{
    const struct
    {
        std::uint32_t grip, white, black, glass;
    } parts[3] { { 0x2a2e35, 0xffffffff, 0x202329, 0x1a1e26 }, { 0x15181d, 0xff2d323c, 0x07080b, 0x141820 }, { 0x14112a, 0xff292546, 0x07060f, 0x151230 } };
    for (size_t i = 0; i < all.size() && i < 3; ++i)
    {
        all[i].grip = { rgb (parts[i].grip), 0.0f, 0.62f, false, 0.55f, 0.035f };
        all[i].white = fitted ({ {}, 0.0f, 0.30f, false, 1.0f, 0.045f, 0.5f }, parts[i].white, all[i]);
        all[i].black = { rgb (parts[i].black), 0.0f, 0.16f, false, 0.45f, 0.04f, 0.6f }; // gloss: a dark mirror
        all[i].glass = { rgb (parts[i].glass), 0.0f, 0.06f, false, 1.0f, 0.06f };
        std::printf ("%s white keys: %08x (want %08x)\n", all[i].name, flatTopOf (all[i], all[i].white), parts[i].white);
    }
    return all;
}

// Pictures side by side: n frames of w x h.
std::vector<std::uint8_t> sideBySide (const std::vector<std::vector<std::uint8_t>>& frames, int w, int h)
{
    const int n = static_cast<int> (frames.size());
    std::vector<std::uint8_t> strip (static_cast<size_t> (n * w * h * 4));
    for (int f = 0; f < n; ++f)
        for (int y = 0; y < h; ++y)
            std::memcpy (&strip[static_cast<size_t> ((y * n * w + f * w) * 4)], &frames[static_cast<size_t> (f)][static_cast<size_t> (y * w * 4)], static_cast<size_t> (w * 4));
    return strip;
}

bool writeHardware (const juce::File& dir, const Look& look)
{
    const juce::String theme = juce::String (look.name).toLowerCase();
    const auto px = [] (float v) { return static_cast<int> (std::lround (v * static_cast<float> (KA::pictureScale))); };
    const auto write = [&] (const char* kind, int w, int h, const std::vector<std::vector<std::uint8_t>>& frames) {
        return writePng (dir.getChildFile (juce::String (kind) + "_" + theme + ".png"), w * static_cast<int> (frames.size()), h, sideBySide (frames, w, h));
    };
    {
        const int w = px (KA::wheelPictureW), h = px (KA::wheelPictureH);
        std::vector<std::vector<std::uint8_t>> frames;
        for (int f = 0; f < KA::wheelFrames; ++f)
        {
            const float turn = 2.0f * pi / static_cast<float> (KA::wheelRibs) * static_cast<float> (f) / static_cast<float> (KA::wheelFrames);
            frames.push_back (renderScene (wheelScene (look, turn), centredFrame (KA::wheelPictureW, KA::wheelPictureH), w, h));
        }
        if (! write ("wheel", w, h, frames))
            return false;
    }
    {
        const int w = px (KA::whitePitch), h = px (KA::whitePictureH);
        if (! write ("white", w, h, { renderScene (whiteScene (look, false), whiteFrame(), w, h), renderScene (whiteScene (look, true), whiteFrame(), w, h) }))
            return false;
    }
    {
        const int w = px (KA::blackWidth + 2.0f * KA::blackMargin), h = px (KA::blackPictureH);
        if (! write ("black", w, h, { renderScene (blackScene (look, false), blackFrame(), w, h), renderScene (blackScene (look, true), blackFrame(), w, h) }))
            return false;
    }
    {
        const int s = px (KA::ledPicture);
        if (! write ("led", s, s, { renderScene (ledScene (look), centredFrame (KA::ledPicture, KA::ledPicture), s, s) }))
            return false;
    }
    {
        const int s = px (KA::sliderPicture);
        if (! write ("slider", s, s, { renderScene (sliderScene (look), centredFrame (KA::sliderPicture, KA::sliderPicture), s, s) }))
            return false;
    }
    std::printf ("%s: wheel, white and black keys, led, slider\n", look.name);
    return true;
}
} // namespace

int main (int argc, char** argv)
{
    juce::ScopedJuceInitialiser_GUI gui; // fonts (the boards' names)
    const auto all = styles();
    const auto themes = withParts (looks());
    if (argc >= 3 && std::strcmp (argv[1], "sheet") == 0)
    {
        // A row per candidate finish; each style twice: its line in a section colour, then in the theme's ink.
        const int tile = argc >= 4 ? std::max (64, std::atoi (argv[3])) : 220;
        const auto finishes = sheetLooks();
        const int cols = 2 * static_cast<int> (all.size()), rows = static_cast<int> (finishes.size());
        std::vector<std::uint8_t> sheet (static_cast<size_t> (cols * tile * rows * tile * 4));
        for (int r = 0; r < rows; ++r)
            for (int c = 0; c < cols; ++c)
            {
                const auto& style = all[static_cast<size_t> (c / 2)];
                Look look = finishes[static_cast<size_t> (r)];
                const std::uint32_t line = c % 2 == 0 ? look.accents[(c / 2) % 3] : look.ink;
                look.paint = { rgb (line), 0.0f, 0.5f, false };
                look.engraving = { rgb (line), 0.0f, 0.35f, false };
                // Each knob at another value, so the pointers show.
                const float value = 0.15f + 0.7f * static_cast<float> (c) / static_cast<float> (std::max (1, cols - 1));
                const float rotation = (135.0f - 270.0f * value) * pi / 180.0f;
                const auto img = render (style, look, rotation, tile, true, true, 1.36f);
                for (int y = 0; y < tile; ++y)
                    std::memcpy (&sheet[static_cast<size_t> (((r * tile + y) * cols * tile + c * tile) * 4)], &img[static_cast<size_t> (y * tile * 4)],
                                 static_cast<size_t> (tile * 4));
                std::printf ("%s %s\n", look.name, style.name);
            }
        return writePng (juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]), cols * tile, rows * tile, sheet) ? 0 : 1;
    }
    if (argc >= 6 && std::strcmp (argv[1], "cases") == 0)
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        dir.createDirectory();
        return writeCaseCandidates (dir, themes, { argv[3], argv[4], argv[5] }) ? 0 : 1;
    }
    if (argc >= 3 && std::strcmp (argv[1], "assets") == 0)
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        dir.createDirectory();
        juce::String paints, engravings;
        for (int k = 0; k < KA::numStyles; ++k)
        {
            const auto& g = KA::geometry[k];
            const auto found = std::find_if (all.begin(), all.end(), [&g] (const Style& st) { return juce::String (st.name).equalsIgnoreCase (g.name); });
            if (found == all.end())
                return 1;
            for (const auto& look : themes)
            {
                // One repeat of the grip, in equal turns: the pictures of the body without its line.
                const int n = g.frames, size = g.picture;
                std::vector<std::uint8_t> strip (static_cast<size_t> (n * size * size * 4));
                for (int f = 0; f < n; ++f)
                {
                    const float turn = g.symmetry > 0 ? 2.0f * pi / static_cast<float> (g.symmetry) * static_cast<float> (f) / static_cast<float> (n) : 0.0f;
                    const auto img = render (*found, look, turn, size, false, false, KA::halfExtent);
                    for (int y = 0; y < size; ++y)
                        std::memcpy (&strip[static_cast<size_t> ((y * n * size + f * size) * 4)], &img[static_cast<size_t> (y * size * 4)], static_cast<size_t> (size * 4));
                }
                const auto file = dir.getChildFile (juce::String ("knob_") + g.name + "_" + juce::String (look.name).toLowerCase() + ".png");
                if (! writePng (file, n * size, size, strip))
                    return 1;
                std::printf ("%s  %d x %d\n", file.getFullPathName().toRawUTF8(), n * size, size);
            }
        }
        for (const auto& look : themes)
        {
            paints << juce::String::toHexString (static_cast<int> (flatTopColour (all[0], look, look.paint))) << " ";
            engravings << juce::String::toHexString (static_cast<int> (flatTopColour (all[0], look, look.engraving))) << " ";
        }
        std::printf ("pointer paint (WHITE DARK NEON): %s\npointer engraving: %s\n", paints.toRawUTF8(), engravings.toRawUTF8());
        return 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "parts") == 0)
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        dir.createDirectory();
        for (const auto& look : themes)
            if (! writeParts (dir, look))
                return 1;
        return 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "case") == 0)
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        dir.createDirectory();
        for (const auto& look : withCase (themes))
            if (! writeCase (dir, look))
                return 1;
        return 0;
    }
    if (argc >= 3 && std::strcmp (argv[1], "hardware") == 0)
    {
        const auto dir = juce::File::getCurrentWorkingDirectory().getChildFile (argv[2]);
        dir.createDirectory();
        for (const auto& look : withHardware (themes))
            if (! writeHardware (dir, look))
                return 1;
        return 0;
    }
    std::printf ("usage: augur_knob_lab sheet <out.png> [tile px] | cases <dir> <white.png> <dark.png> <neon.png> | assets <dir> | parts <dir> | case <dir> | hardware <dir>\n");
    return 1;
}
