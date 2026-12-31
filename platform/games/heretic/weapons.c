/* What Heretic's held weapons are made of, by palette index (Game_WeaponMaterials,
   scene3d/weapon_materials.cpp; PLAN-weapon-materials.md, "DOOM and Heretic").

   Sparse on purpose: every index not listed stays AUTO, the automatic gloss, speculars
   and bump the weapons had before (weapon_lighting.h). The metal stays AUTO throughout
   (the Gauntlets, the Wand's claw, the Hellstaff's ring, the Firemace, which has no table
   at all). Only what that guess gets wrong is named: the bare arm (skin), wood, gold,
   bone, the dragon scales, and the glows (the tome's lightning, charges and sparks), which
   now light the hand and the room while they show.

   The ranges, by the palette (PLAYPAL):
     0-1 black; 2-35 grey; 36-51 grey-green; 52-65 blue-grey; 66-79 dark to mid brown
     (the staff's wood and the arm's shadows alike); 80-94 tan to pale skin; 95-110 brown
     to tan (wood, bone); 111-120 dark red-brown (wood grain, scales, gold's shadow); 121-136 gold; 137-143 orange; 144 yellow; 145-160 red;
     161-168 pink; 169-175 purple; 176-208 blue to cyan; 209-224 green; 225-240
     green-grey; 241-247 fire. */
#include <string.h>
#include "../../game_profile.h"

enum {
    AUTO = GAME_WM_AUTO, SKIN = GAME_WM_SKIN, LEATHER = GAME_WM_LEATHER, GOLD = GAME_WM_GOLD,
    GLOW = GAME_WM_GLOW, BONE = GAME_WM_BONE, GEM = GAME_WM_GEM, WOOD = GAME_WM_WOOD
};

/* sprite: the lump's first four letters; frames: the frame letters it holds for, ""
   for all. Later lines win over earlier ones. */
static const struct { const char *sprite, *frames; unsigned char low, high, material; } ranges[] = {
    /* Staff: a wooden staff with steel caps, the arm gripping it in B, C, G and H. Wood
       and arm share the browns, so the arm's frames are skin and the boxes below give the
       staff back its wood. With the tome it crackles blue (D-H). */
    {"STFF", "ADEF", 66, 95, WOOD},
    {"STFF", "BCGH", 66, 95, SKIN},
    {"STFF", "", 96, 118, WOOD},   /* the grain's dark streaks run down the gold's dark reds */
    {"STFF", "", 176, 208, GLOW},

    /* Gauntlets of the Necromancer: steel (AUTO); green lightning, red with the tome
       (fullbright in D-F and L-N: the gauntlet is relit, only the lightning glows). */
    {"GAUN", "", 145, 168, GLOW},
    {"GAUN", "", 209, 224, GLOW},

    /* Elven Wand: a gold bulb held in a grey claw (AUTO) on a twisted wooden haft; the
       claw's eyes and the shot's flare glow. */
    {"GWND", "", 66, 79, WOOD},
    {"GWND", "", 95, 113, WOOD},
    {"GWND", "", 114, 136, GOLD},
    {"GWND", "", 137, 168, GLOW},
    {"GWND", "", 241, 247, GLOW},

    /* Ethereal Crossbow: a wooden bow and stock, steel fittings (AUTO), the green bolt
       and its yellow spark. */
    {"CRBW", "", 66, 79, WOOD},
    {"CRBW", "", 95, 111, WOOD},
    {"CRBW", "", 141, 144, GLOW},
    {"CRBW", "", 209, 224, GLOW},

    /* Dragon Claw: a bare arm in a bracer of red scales, its gold rim, bone horns, blue
       sparks as it fires. */
    {"BLSR", "", 66, 95, SKIN},
    {"BLSR", "", 96, 110, BONE},
    {"BLSR", "", 111, 118, LEATHER},   /* the scales' dark reds */
    {"BLSR", "", 119, 136, GOLD},
    {"BLSR", "", 145, 160, LEATHER},
    {"BLSR", "", 176, 208, GLOW},

    /* Hellstaff: a skull (lit pale by its own shot in G) in a grey-green ring (AUTO); red
       sparks run round the ring. */
    {"HROD", "", 88, 111, BONE},
    {"HROD", "", 145, 168, GLOW},

    /* Phoenix Rod: gold, its red gem charging (B) and its flame after the shot (D). C, the
       shot's fireball, keeps today's fullbright frame: its fire is painted in the gold's
       own yellows. */
    {"PHNX", "ABD", 111, 143, GOLD},
    {"PHNX", "A", 145, 160, GEM},
    {"PHNX", "BD", 145, 160, GLOW},
};

/* Boxes where the palette cannot tell: the staff's wood in the frames whose arm shares
   its browns (lump coordinates; the arm grips it lower down). */
static const struct { const char *sprite, *frames; game_weapon_box box; } boxes[] = {
    {"STFF", "B", {0, 0, 122, 101, 66, 95, WOOD}},
    {"STFF", "G", {0, 0, 122, 105, 66, 95, WOOD}},
    {"STFF", "C", {0, 0, 46, 38, 66, 95, WOOD}},
    {"STFF", "C", {0, 77, 48, 122, 66, 95, WOOD}},
    {"STFF", "H", {0, 0, 50, 42, 66, 95, WOOD}},
    {"STFF", "H", {0, 81, 50, 126, 66, 95, WOOD}},
};

int Game_WeaponMaterialBoxes(const char *lump, game_weapon_box *out, int max)
{
    int count = 0;
    for (size_t i = 0; i < sizeof boxes / sizeof boxes[0] && count < max; ++i) {
        if (strncmp(lump, boxes[i].sprite, 4) != 0) continue;
        if (boxes[i].frames[0] && (!lump[4] || !strchr(boxes[i].frames, lump[4]))) continue;
        out[count++] = boxes[i].box;
    }
    return count;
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
