/* What whole-level lighting's bounce takes from the surfaces and from the sky (PLAN-overcast.md):
   how much of the light a surface gives back (bounce_albedo.cpp) and how the light of an
   overcast sky falls across the dome (bounce_dome.cpp). Classic lighting keeps the displayed
   colours and the even dome. */
#ifndef DOOM_SCENE3D_BOUNCE_INPUTS_H
#define DOOM_SCENE3D_BOUNCE_INPUTS_H
#include <array>

namespace doom3d {
struct Image;
// The artwork's mean colour in linear light: each texel's palette colour taken to the power 2.2
// before the mean. Kept with the image.
const std::array<float,3> &linearAverageColor(Image &image);
// A displayed colour (0..1) in linear light.
std::array<float,3> linearColor(const std::array<float,3> &shown);
// A linear mean as the bounce's reflectance: times surfaceReturn, its hue kept, no channel past
// bounceReturnCap (nothing returns all it gets).
constexpr float bounceReturnCap=0.85f;
void bounceReturn(std::array<float,3> &albedo,float surfaceReturn);
// surfaceReturn as the linear reflectance takes it: the setting; dev tools: DERP_SURFACERETURN=x
// tries another, past the menu's 1-3.
float bounceSurfaceReturn();
// Dev tools: DERP_ALBEDO=display reflects the displayed colours as before (surfaceReturn
// lightening them, decorations as drawn); DERP_OVERCAST=0 the old dome (walls' sky share
// doubled, the last pass's shoulder, the bounce kept to 2, no zenith weighting). Both false
// without the dev tools.
bool bounceAlbedoDisplay();
bool bounceOvercastOff();
// How the new dome's last pass takes the sky's share (with eye adaptation), view the share of the
// sky seen: skyLastDay view*day, open level ground at the day's level as before and the rest in
// proportion below it, at the scale the sun is drawn at; skyLastGain view*gain, the true strength
// the passes before it carry (no cap: open ground four times as bright, the sky outshining the
// sun, DOOM's yards washed out blue); skyLastCap min(day, view*gain), the old cap (all that sees a
// quarter of the sky or more alike). Dev tools: DERP_SKYLAST=day|gain|cap.
enum SkyLast { skyLastDay, skyLastGain, skyLastCap };
SkyLast bounceSkyLast();
// How overcast the sky the bounce gathers is: 1 with no sun up (night, a storm map where the bolt
// holds the sun's place, the sun switched off), the weather's overcast() with one; 0 for the old dome.
float bounceOvercast(bool sunUp);
// The weight of a ray that reached the sky at height z (its direction's z, 0 at the horizon, 1
// straight up) under a sky that much overcast: the CIE standard overcast sky (1+2z)/3, times 9/7
// so level ground open to the whole sky keeps its light; 1 under a clear sky.
inline float overcastWeight(float z,float overcast) {return 1+overcast*((1+2*z)*(3.0f/7.0f)-1);}
} // namespace doom3d
#endif
