/* Whether a wall texture's art glows, for the ambience: a computer or screen
 * hums only when its screens are lit. Back to Saturn X names plain grey
 * panelling COMP2 to COMP7 and COMPTK*, which have nothing lit to hum. The
 * renderer's scene3d/images.cpp sets it; NULL (no renderer) means every
 * named computer hums, as before. */
#ifndef DOOM_AUDIO_WALL_GLOW_H
#define DOOM_AUDIO_WALL_GLOW_H
extern int (*Ambience_WallGlows)(int texture);
#endif
