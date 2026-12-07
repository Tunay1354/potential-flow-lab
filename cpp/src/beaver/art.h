// art.h — the beaver's pixel art, drawn by code (1.x app/beaver/art.py, exactly: the same shapes, the same pixels —
// golden v221_beaver_art.json). Every pose is a list of simple shapes (ellipses, rotated rectangles, polygons) in "art
// pixels"; a frame is rasterized at one sample per art pixel and then enlarged by whole device pixels per art pixel, so
// it stays crisp at any display scale. Because the shapes are rasterized fresh, a rotated or shrunk frame (tumbling,
// spinning down a drain) is as crisp as the upright one.
//
// Kinds: Perch (peeking over the ruler), Front, Side (standing / walking, facing right), Swim (carried by the flow,
// facing right). All frames share one canvas (CANVAS × CANVAS art pixels) centred on the pose's pivot, so a sprite does
// not jump between frames; feet(kind) is how far the feet are below the centre (art pixels, upright).
#pragma once

#include <QImage>

#include <string>
#include <vector>

namespace flowy::beaver {

inline constexpr int CANVAS = 48;

enum class Kind { Front, Side, Swim, Perch };
enum class Mood { Open, Closed, Happy, Worried, Dizzy };

struct Pose {
    Mood mood = Mood::Open;
    int f = 0;                 // bandana flutter frame 0 … 2
    bool armUp = false;        // Front: held (both arms up)
    bool tap = false;          // Front: a paw on the glass
    int step = 0;              // Side: walking −1 / 0 / 1
    int phase = 0;             // Swim: paddling 0 / 1
    bool operator==(const Pose &) const = default;
};

double feet(Kind kind);        // art px from the canvas centre down to the feet
const char *kindName(Kind kind);
const char *moodName(Mood mood);

// the pose rasterized: CANVAS × CANVAS palette letters ('.' = transparent, else the 1.x PAL key), row by row
std::string rasterize(Kind kind, const Pose &pose, double rotDeg = 0.0, double shrink = 1.0, bool flip = false);
// a palette letter's colour (RGB)
QRgb paletteColour(char key);

// device pixels per art pixel: about 2 logical pixels, always a whole number of device pixels
int artScale(double dpr);

// the pose as an RGBA image of CANVAS · scale device pixels (cached; rotation in 5° steps, size in 5 % steps)
QImage frame(Kind kind, int scale, const Pose &pose, double rotDeg = 0.0, double shrink = 1.0, bool flip = false);
// the steps frame() rounds to (1.x art.frame)
double roundRotation(double rotDeg);
double roundShrink(double shrink);

}  // namespace flowy::beaver
