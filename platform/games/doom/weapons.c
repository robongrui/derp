/* What DOOM's held weapons are made of, by palette index (Game_WeaponMaterials,
   scene3d/weapon_materials.cpp; PLAN-weapon-materials.md, "DOOM and Heretic").

   Sparse on purpose: every index not listed stays AUTO, the automatic gloss, speculars
   and bump the guns were tuned with (weapon_lighting.h). All the metal stays AUTO, and
   the chaingun and rocket launcher have no table at all. Named are the marine's hand
   and arm (skin: warm edges, no metal gloss or mirror on the knuckles) and the BFG's
   lights (glow).

   Only the weapon frames themselves: the flash layers (PISF, SHTF, CHGF, MISF, PLSF,
   BFGF) and the super shotgun's own flash frames (SHT2 I, J) keep no table, so the
   muzzle flash and its light stay exactly as they were.

   The shotgun's pump is painted in the hand's browns and mostly under the fingers; it
   shades as skin, which reads close to wood (both near matte), so no boxes.

   The ranges, by the palette (PLAYPAL):
     0-15 black, dark brown and olive; 16-47 pink to dark red; 48-79 pale peach to dark
     brown (the hand); 80-111 grey; 112-127 green; 128-159 tan, olive; 160-167 yellow to
     brown; 168-191 red; 192-207 blue; 208-223 white to orange (209-211 the fist's
     palest skin); 224-231 yellow; 232-239 dark browns; 240-247 dark blue. */
#include <string.h>
#include "../../game_profile.h"

enum { AUTO = GAME_WM_AUTO, SKIN = GAME_WM_SKIN, GLOW = GAME_WM_GLOW };

/* sprite: the lump's first four letters; frames: the frame letters it holds for, ""
   for all. Later lines win over earlier ones. */
static const struct { const char *sprite, *frames; unsigned char low, high, material; } ranges[] = {
    /* Fist: the bare hand and hairy forearm, its palest light in the oranges' whites. */
    {"PUNG", "", 48, 79, SKIN},
    {"PUNG", "", 209, 211, SKIN},

    /* The hand round the pistol, the chainsaw's grips, the shotguns and the plasma gun. */
    {"PISG", "", 48, 79, SKIN},
    {"SAWG", "", 48, 79, SKIN},
    {"SHTG", "", 48, 79, SKIN},
    {"SHT2", "ABCDEFGH", 48, 79, SKIN},
    {"PLSG", "", 48, 79, SKIN},

    /* BFG 9000: its red indicator lights, dim at rest (A), lit as it charges (B). */
    {"BFGG", "", 174, 191, GLOW},
};

int Game_WeaponMaterialBoxes(const char *lump, game_weapon_box *out, int max)
{
    (void)lump; (void)out; (void)max;
    return 0;
}

int Game_WeaponMaterials(const char *lump, unsigned char table[256])
{
    int found = 0;
    if (!lump[0]) return 1;
    memset(table, AUTO, 256);
    for (size_t i = 0; i < sizeof ranges / sizeof ranges[0]; ++i) {
        if (strncmp(lump, ranges[i].sprite, 4) != 0) continue;
        if (ranges[i].frames[0] && (!lump[4] || !strchr(ranges[i].frames, lump[4]))) continue;
        found = 1;
        for (int p = ranges[i].low; p <= ranges[i].high; ++p) table[p] = ranges[i].material;
    }
    return found;
}
