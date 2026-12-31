/* Total conversions that paint their own pictures over the game WAD's
 * texture names (Batman Doom). DERP's lights, materials and sounds go by
 * those names, so such a WAD lights its curtains as magma and its crowds as
 * fire. The launcher asks before playing one (load_list.c). */
#ifndef DERP_LAUNCHER_REPAINTED_H
#define DERP_LAUNCHER_REPAINTED_H
#ifdef __cplusplus
extern "C" {
#endif

/* Past this many repainted wall patches and flats a WAD is a conversion: Batman Doom repaints
   357 of DOOM II's, Hacx 565; Back to Saturn X, which names its own art, 20 (its liquids and
   step risers); SIGIL, SIGIL II, the Master Levels and No Rest for the Living none. */
#define REPAINTED_WARN 100

/* How many of the game WAD's wall patches (PNAMES) and flats this WAD carries under the same
   name with another picture, compared in colour through each one's palette; switches aside.
   0 when either file cannot be read. */
int Repainted_Count(const char *game_wad, const char *wad);

#ifdef __cplusplus
}
#endif
#endif
