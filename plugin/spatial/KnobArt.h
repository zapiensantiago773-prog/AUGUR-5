#pragma once

#include <cmath>
#include <cstdint>

// The knobs of the spatial interface are modelled in 3D and ray traced by tools/knob_lab (augur_knob_lab assets)
// into pictures of their bodies, plugin/resources/knobs/knob_<style>_<theme>.png: a row of pictures across one
// repeat of the body's grip (a round body: one picture). The line on the top is painted over them at run time,
// through the same camera, so it turns smoothly. Both sides read the numbers below.
namespace augur5::spatial::knobart
{
inline constexpr float tiltDegrees = 24.0f;  // the camera: above the knob, leaning toward the player
inline constexpr float halfExtent = 1.22f;   // half a picture's side, in the knob's units (its radius is about 1)
inline constexpr float centreHeight = 0.45f; // the picture's centre: this fraction of the knob's height above the panel

enum class Style
{
    turret, // a cone with a turned metal top and an engraved line (the small knobs)
    knurl,  // a straight knurled cylinder, a turned ring and a metal centre (the middle sizes)
    skirt   // a knurled skirt under a smooth cap with a metal top (the large knobs)
};
inline constexpr int numStyles = 3;

struct Geometry
{
    const char* name;      // in the pictures' file names
    float radius, height;  // the outer radius (the knob's diameter on the panel is twice it) and the height
    float pointerZ;        // the height of the top the line lies on
    float pointerFrom, pointerTo, pointerHalfWidth;
    bool engraved;         // cut into the metal and filled dark (else painted on)
    int symmetry;          // the body repeats every 360 / symmetry degrees (0: round)
    int frames;            // pictures across one repeat
    int picture;           // pixels on a picture's side (twice the largest size the style is drawn at)
};

inline constexpr Geometry geometry[numStyles] {
    { "turret", 0.96f, 0.82f, 0.812f, 0.08f, 0.50f, 0.032f, true, 0, 1, 112 },
    { "knurl", 0.92f, 0.78f, 0.74f, 0.66f, 0.86f, 0.032f, false, 40, 6, 176 },
    { "skirt", 0.98f, 0.80f, 0.79f, 0.36f, 0.62f, 0.032f, false, 32, 8, 224 },
};

// The themes the pictures are made for, in ThemeId's order (Look.h): their names in the files.
inline constexpr const char* themeNames[3] { "white", "dark", "neon" };

//==============================================================================
// The keys, the section plates and their screws are modelled the same way, with the knobs' camera and light
// (augur_knob_lab parts): plugin/resources/knobs/key_<theme>.png (a key up, then pressed down), plate_<theme>.png,
// screw_<theme>.png and fader_<theme>.png. A key or plate is modelled once; the interface repeats the uniform middle row and column of its
// picture to fit any size, so the corners and edges keep their modelled shape. Lengths in the interface's pixels.
inline constexpr float modelUnit = 10.0f; // interface pixels per unit of the tracer (keys, plates, screws)
inline constexpr int pictureScale = 4;    // a picture's pixels per interface pixel (sharp up to a 4x display)

inline float tiltCos() { return std::cos (tiltDegrees * 3.14159265358979f / 180.0f); }
inline float tiltSin() { return std::sin (tiltDegrees * 3.14159265358979f / 180.0f); }

// A square key in a cut-out of the panel. Its outline (the cut-out at the sides and the front, the cap's back edge on
// top) is keySize across in the picture, keyMargin around it for the shadow.
inline constexpr float keySize = 40.0f, keyMargin = 2.5f;
inline constexpr float keyCorner = 3.0f; // the cap's corners, seen from above
inline constexpr float keyRound = 1.3f;  // its edges, rounded
inline constexpr float keyUp = 8.0f;     // its height over the panel, up
inline constexpr float keyDown = 4.0f;   // pressed (or latched on)
inline constexpr float keyGap = 1.0f;    // the cut-out's gap around the cap
inline constexpr float keyWell = 6.0f;   // the cut-out's depth

// The cap's top face inside a key's outline (x, y, width, height), the cap at a height between keyDown and keyUp.
struct Face
{
    float x, y, w, h;
};
inline Face keyFace (float x, float y, float w, float h, float height)
{
    const float top = y + (keyUp - height) * tiltSin();
    const float bottom = y + h - keyGap * tiltCos() - height * tiltSin();
    return { x + keyGap, top, w - 2.0f * keyGap, bottom - top };
}
// The picture's row the interface repeats (or leaves out) to fit a key's height: the middle of the top face.
inline float keyCutRow()
{
    const auto f = keyFace (0.0f, 0.0f, keySize, keySize, 0.5f * (keyUp + keyDown));
    return keyMargin + f.y + 0.5f * f.h;
}

// A section plate on the desk: the layout's rectangle is its top face, its front face shows below (plateThick high).
// The picture: the top face plateSize across, plateMargin around it, the front face under it (plateFrontRoom).
inline constexpr float plateSize = 112.0f, plateMargin = 8.0f;
inline constexpr float plateCorner = 16.0f, plateRound = 3.0f, plateThick = 14.0f; // the rounded top edge: bare metal
inline constexpr float plateFrontRoom = 6.0f; // whole pixels over the front face's height on screen
inline float plateFront() { return plateThick * tiltSin(); }
inline float plateCutRow() { return plateMargin + 0.5f * plateSize; }

// A fader's cap (fader_<theme>.png): a block across its slot, its top dipped, a line painted across it. The picture
// faderPicture across, centred on the cap's footprint on the panel.
inline constexpr float faderWidth = 26.0f, faderDepth = 15.0f, faderHeight = 9.0f, faderPicture = 36.0f;
inline float faderLineRise() { return faderHeight * tiltSin(); } // the painted line above the footprint's centre, on screen

// A hex socket screw in each corner of a plate, three turns of it.
inline constexpr float screwRadius = 3.4f, screwInset = 11.0f, screwPicture = 12.0f;
inline constexpr int screwFrames = 3;

//==============================================================================
// The rest of the hardware (augur_knob_lab hardware), with the same camera and light.
//
// PITCH / MOD (wheel_<theme>.png, wheelFrames pictures across one rib of its grip): a ribbed wheel in a slot of the
// strip's deck, its axis across, its top wheelRise over the deck. The picture is the slot's outline (wheelPictureW x
// wheelPictureH, centred on the slot) with its shadow; the lit marker band is painted at run time on the wheel's face.
inline constexpr float wheelSlotW = 32.0f, wheelSlotH = 100.0f, wheelSlotCorner = 5.0f, wheelSlotDepth = 30.0f;
inline constexpr float wheelRadius = 60.0f, wheelRise = 11.0f, wheelWidth = 24.0f, wheelEdge = 2.2f;
inline constexpr float wheelPictureW = 34.0f, wheelPictureH = 104.0f;
inline constexpr int wheelRibs = 60, wheelFrames = 6;
inline constexpr float wheelTravel = 0.55f; // radians the wheel turns each way of its middle
// A point of the wheel's face `angle` radians from its top (toward the back), on screen: pixels up from the slot's
// centre; and whether the deck hides it (under the slot's edge).
inline float wheelRowAt (float angle)
{
    const float axis = wheelRise - wheelRadius;
    return wheelRadius * std::sin (angle) * tiltCos() + (axis + wheelRadius * std::cos (angle)) * tiltSin();
}
inline bool wheelShows (float angle) { return wheelRise - wheelRadius + wheelRadius * std::cos (angle) > 0.0f && std::abs (angle) < 1.4f; }

// The keyboard (white_<theme>.png, black_<theme>.png: a key up, then held down). A white key is modelled whitePitch
// across with whiteGap between keys, its top whiteThick over the keybed; its picture is one pitch across and
// whitePictureH high, the bottom row just under its front face. A black key stands blackRise over the white keys,
// blackWidth across at its foot and blackTop on top, its front sloping back blackSlope; its picture has blackMargin
// round the key for its shadow on the white keys, the bottom margin under its foot's front edge. The interface repeats
// each picture's uniform middle row and column to fit the keys' size. Held keys sink whiteDrop / blackDrop.
inline constexpr float whitePitch = 40.0f, whiteGap = 1.4f, whiteThick = 12.0f, whiteRound = 0.9f, whiteFrontRound = 2.2f;
inline constexpr float whitePictureH = 120.0f, whiteDrop = 2.2f;
inline constexpr float blackWidth = 24.0f, blackTop = 19.0f, blackRise = 9.0f, blackSlope = 3.5f, blackRound = 1.2f;
inline constexpr float blackMargin = 5.0f, blackPictureH = 100.0f, blackDrop = 2.5f;
inline float whiteFrontFace() { return whiteThick * tiltSin(); } // the front face of a white key on screen

// An LED (led_<theme>.png): a dome lens in a turned bezel, ledPicture across, centred on its axis on the panel.
inline constexpr float ledBezel = 4.8f, ledLens = 3.2f, ledBezelTop = 0.9f, ledDome = 1.9f, ledPicture = 14.0f;
inline float ledLensRise() { return (ledBezelTop + 0.5f * ledDome) * tiltSin(); } // the lens's middle above the axis, on screen

// A matrix amount's cap (slider_<theme>.png): a small block across its groove, a ridge along its top with a painted
// line. The picture sliderPicture across, centred on its footprint.
inline constexpr float sliderLength = 7.0f, sliderAcross = 19.0f, sliderHeight = 6.0f, sliderPicture = 26.0f;

//==============================================================================
// The case (augur_knob_lab case: cheek_<theme>.png, the left cheek then the right, each the canvas's height): the
// instrument as one object, seen as the knobs are. The panel lies sunk in it: behind it the back rail (the header
// stands on it) is higher, in front of it the panel's edge steps down to the strip's deck, and at each end a cheek
// stands higher than both. Toward the window's edges the camera looks across the instrument as a perspective view
// does there, so each cheek's inner wall shows: the view is oblique, a point `height` pixels over the panel shows
// lean * height toward the window's edge from where it stands (rows as every other picture). The lean grows down the
// canvas as the instrument comes nearer: the walls widen toward the player and the cheeks' tops close in toward the
// back, as the sides of an instrument do in a photograph from above its middle.
// Lengths in canvas pixels (the design canvas: caseWidth x caseHeight).
inline constexpr float caseWidth = 1536.0f, caseHeight = 1024.0f;
inline constexpr float caseLeanTop = 0.10f, caseLeanBottom = 0.34f; // at the canvas's top row and at its bottom
inline float caseLeanAt (float row) { return caseLeanTop + (caseLeanBottom - caseLeanTop) * row / caseHeight; }
inline constexpr float backRow = 100.0f;  // the back rail's front edge: the canvas row where it steps down to the panel
inline constexpr float backRise = 16.0f;  // the back rail over the panel
inline constexpr float stepRow = 756.0f;  // the panel's front edge: the canvas row where it steps down to the strip
inline constexpr float stepDrop = 30.0f;  // the strip's deck, under the panel
inline constexpr float cheekRise = 40.0f; // a cheek's top over the panel
inline constexpr float cheekFoot = 44.0f; // its inner wall's foot on the panel, from the window's edge
inline constexpr float cheekTop = 30.0f;  // its top face across
inline constexpr float cheekRoundOuter = 7.0f, cheekRoundInner = 5.0f; // its long top edges, rounded
inline constexpr float cheekPicture = 80.0f; // a cheek's picture across (its shadow on the deck in it)
// The front faces of the back rail and of the panel's edge on screen; a cheek's inner top edge at a row (from the
// window's edge).
inline float backFace() { return backRise * tiltSin(); }
inline float stepFace() { return stepDrop * tiltSin(); }
inline float cheekInnerTopAt (float row) { return cheekFoot - caseLeanAt (row) * cheekRise; }
} // namespace augur5::spatial::knobart
