/* Heretic's answers to platform/game_profile.h. */
#include <math.h>
#include "doomdef.h"
#include "p_local.h"
#include "sounds.h"
#include "i_sound.h"
#include "../../game_profile.h"
#include "../../wad_probe.h"

const char *Game_Title(void) { return "Heretic"; }
const char *Game_ConfigFile(void) { return "heretic.cfg"; }
int Game_WadKind(void) { return DOOM_WAD_HERETIC; }
const char *Game_ConfigDefaults(void)
{
    return "key_up 119\nkey_down 115\nkey_strafeleft 97\nkey_straferight 100\n"
           "key_use 32\nkey_fire 157\nmouse_sensitivity 5\n"
           "sfx_volume 10\nmusic_volume 7\nsnd_channels 8\n";
}

/* The bindings: g_binds.h's variables, as F4's Bindings page lists them. */
#define BIND(name, title, section, role, key, key2, pad) extern int key_##name, key2_##name, pad_##name;
#define PRESS(name, title, section, key, pad) extern int pad_##name;
#include "g_binds.h"
#undef BIND
#undef PRESS
static const game_action actions[] = {
#define BIND(name, title, section, role, key, key2, pad) \
    {title, section, {&key_##name, &key2_##name, &pad_##name}, {key, key2, pad}, GAME_ACTION_##role, KEY_NONE},
#define PRESS(name, title, section, key, pad) \
    {title, section, {NULL, NULL, &pad_##name}, {KEY_NONE, KEY_NONE, pad}, GAME_ACTION_PRESS, key},
#include "g_binds.h"
#undef BIND
#undef PRESS
};
const game_action *Game_Actions(int *count)
{
    *count = (int)(sizeof(actions) / sizeof(actions[0]));
    return actions;
}

int MN_PadMode(void);
extern boolean automapactive;
game_pad_mode Game_PadMode(void)
{
    int menu = MN_PadMode();
    if (menu) return (game_pad_mode)menu;
    return gamestate == GS_LEVEL && automapactive ? GAME_PAD_AUTOMAP : GAME_PAD_PLAY;
}

/* The player's own weapons, pain, landing and death; the gauntlets' sounds
   come every few tics while they run, so their holds join into one buzz. */
int Game_SoundRumble(int id, game_rumble *r)
{
    static const struct { int id; game_rumble rumble; } tuned[] = {
        {sfx_stfhit,  {0.45f, 0.30f, 0.30f, 0, 0.03f, 0.12f}},
        {sfx_stfpow,  {0.70f, 0.45f, 0.45f, 0, 0.05f, 0.20f}},
        {sfx_gldhit,  {0.25f, 0.35f, 0.40f, 0, 0.02f, 0.08f}},
        {sfx_bowsht,  {0.55f, 0.35f, 0.65f, 0, 0.04f, 0.20f}},
        {sfx_blssht,  {0.40f, 0.40f, 0.50f, 0, 0.03f, 0.12f}},
        {sfx_hrnsht,  {0.10f, 0.40f, 0.25f, 0, 0.02f, 0.05f}},
        {sfx_phosht,  {0.90f, 0.40f, 0.85f, 0.02f, 0.10f, 0.35f}},
        {sfx_lobsht,  {0.50f, 0.25f, 0.45f, 0, 0.04f, 0.18f}},
        {sfx_gntuse,  {0.15f, 0.35f, 0, 0, 0.13f, 0.04f}},
        {sfx_gntful,  {0.30f, 0.65f, 0.25f, 0, 0.13f, 0.04f}},
        {sfx_gnthit,  {0.55f, 0.90f, 0.45f, 0, 0.13f, 0.05f}},
        {sfx_plroof,  {0.60f, 0.15f, 0, 0, 0.03f, 0.25f}},
        {sfx_plrpai,  {0.85f, 0.55f, 0, 0, 0.05f, 0.55f}},
        {sfx_plrdth,  {1.00f, 0.45f, 0, 0, 0.20f, 1.60f}},
        {sfx_plrwdth, {1.00f, 0.45f, 0, 0, 0.20f, 1.60f}},
        {sfx_plrcdth, {1.00f, 0.60f, 0, 0, 0.25f, 1.80f}},
    };
    for (unsigned i = 0; i < sizeof(tuned) / sizeof(tuned[0]); ++i)
        if (tuned[i].id == id) { *r = tuned[i].rumble; return 1; }
    return 0;
}

int Game_ThinkerIsMobj(const struct thinker_s *thinker)
{
    return thinker->function == (think_t)P_MobjThinker;
}

void Game_LightSwings(game_swing_visit visit, void *data)
{
    for (thinker_t *th = thinkercap.next; th && th != &thinkercap; th = th->next)
    {
        const sector_t *sector = NULL;
        int low = 0, high = 0, smooth = 0;
        if (th->function == (think_t)T_LightFlash)
        { lightflash_t *l = (lightflash_t *)th; sector = l->sector; low = l->minlight; high = l->maxlight; }
        else if (th->function == (think_t)T_StrobeFlash)
        { strobe_t *l = (strobe_t *)th; sector = l->sector; low = l->minlight; high = l->maxlight; }
        else if (th->function == (think_t)T_Glow)
        { glow_t *l = (glow_t *)th; sector = l->sector; low = l->minlight; high = l->maxlight; smooth = 1; }
        /* A flicker darker than its neighbours (low = darkest neighbour + 16, above the
           sector's own level) swings between the two all the same: still a swing. */
        if (low > high) { int t = low; low = high; high = t; }
        if (sector && high > low) visit((int)(sector - sectors), low, high, smooth, data);
    }
}

game_thing_role Game_ThingRole(int type)
{
    switch (type)
    {
    case MT_PHOENIXFX1: return GAME_THING_ROCKET;
    case MT_HORNRODFX2: return GAME_THING_BIG_SHOT;
    case MT_BLOOD: return GAME_THING_BLOOD;
    case MT_TFOG: return GAME_THING_TELEPORT_FOG;
    case MT_POD: return GAME_THING_BARREL;
    default: return GAME_THING_OTHER;
    }
}

/* Heretic's blood is its own: one colour for all. */
game_blood_tint Game_BloodTint(int type) { (void)type; return GAME_BLOOD_RED; }

/* A pod bursts in four frames and explodes on the third (A_Explode in
   S_POD_DIE3), so its frames take the barrel's places 1 to 4. */
int Game_Explosions(void) { return 0; }

int Game_BlastFrame(const struct mobj_s *thing)
{
    int state;
    if (thing->type != MT_POD || !thing->state) return -1;
    state = (int)(thing->state - states);
    return state >= S_POD_DIE1 && state <= S_POD_DIE4 ? 1 + state - S_POD_DIE1 : -1;
}

void Game_MuzzleFlash(int weapon, float *radius, float *strength, int *flashstate)
{
    if (weapon == wp_phoenixrod || weapon == wp_skullrod) { *radius = 480; *strength = 2.6f; }
    else if (weapon == wp_crossbow || weapon == wp_blaster) { *radius = 448; *strength = 2.4f; }
    *flashstate = weapon >= 0 && weapon < NUMWEAPONS && wpnlev1info[weapon].flashstate
        ? wpnlev1info[weapon].flashstate : -1;
}

/* Heretic's weapons throw their own art; no fire at a barrel. */
int Game_MuzzleFire(int weapon) { (void)weapon; return 0; }

int Game_MonsterBooted(const struct mobj_s *mo) { (void)mo; return 0; }
int Game_MonsterClawed(const struct mobj_s *mo) { (void)mo; return 0; }

int Game_WeaponHeft(int weapon)
{
    if (weapon == wp_phoenixrod || weapon == wp_mace) return 2;
    if (weapon == wp_crossbow || weapon == wp_blaster || weapon == wp_skullrod) return 1;
    return 0;
}

game_skeleton Game_Skeleton(int type) { (void)type; return GAME_SKELETON_NONE; }
int Game_BodyMaterials(int type) { (void)type; return 0; }
int Game_BulletCount(void) { return 0; }
int Game_BulletStretch(int index, float from[3], float to[3]) { (void)index; (void)from; (void)to; return 0; }
int Game_HeadKill(const struct mobj_s *thing) { (void)thing; return 0; }
int Game_BodyBall(int type) { (void)type; return 0; }
int Game_DeathSpawns(int type) { (void)type; return 0; }
int Game_BodyFat(int type) { (void)type; return 0; }
int Game_MouthOpen(const struct mobj_s *thing) { (void)thing; return 0; }
int Game_SkeletonFinished(int type) { (void)type; return 0; }

int Game_ShootsHitscan(const struct mobj_s *monster) { (void)monster; return 0; }

int Game_MeleeWeapon(const struct mobj_s *shooter)
{
    if (!shooter || !shooter->player) return 0;
    return shooter->player->readyweapon == wp_staff ? 1 : shooter->player->readyweapon == wp_gauntlets ? 2 : 0;
}

/* lookdir 173 aims at slope 1 (P_SpawnPlayerMissile); -110 to 90 as the
   look keys allow. Mouselook adds to it, keeping the fraction for next time. */
int Game_LookPitch(float *pitch)
{
    *pitch = atanf(players[displayplayer].lookdir/173.0f);
    return 1;
}

void Game_Look(float delta)
{
    static float rest;
    player_t *player = &players[consoleplayer];
    float target = tanf(atanf(player->lookdir/173.0f)+delta)*173.0f+rest;
    int look;
    if (target > 90) target = 90;
    if (target < -110) target = -110;
    look = (int)lroundf(target);
    rest = target-look;
    player->lookdir = look;
    player->centering = false;
}

/* Pale stone: the linear mean keeps it from lighting itself up. */
int Game_BounceAsDrawn(void) { return 0; }

int Game_Sprite(game_sprite_role role)
{
    switch (role)
    {
    case GAME_SPRITE_BLOOD: return SPR_BLOD;
    case GAME_SPRITE_PUFF: return SPR_PUF2;
    case GAME_SPRITE_EXPLOSION: return SPR_XPL1;
    case GAME_SPRITE_TORCH: return SPR_TRCH;
    }
    return -1;
}

/* No glass in the windows, nothing to shoot out (torches and gems aren't
   bulbs), and no flashlight: the Torch item is Heretic's light. No made-up
   wind either: Heretic places its own wind sounds (MT_SOUNDWIND), and what
   the game has itself wins. Its aiming is its own too: autoaim, else the
   lookdir. */
void Game_SetRandomPitch(int enabled) { (void)enabled; }
void Game_SetMonsterVoices(int enabled) { (void)enabled; }
int Game_HasEffect(game_effect effect)
{
    switch (effect)
    {
    case GAME_EFFECT_WINDOW_GLASS: case GAME_EFFECT_SHOOTABLE_LIGHTS: case GAME_EFFECT_FLASHLIGHT:
    case GAME_EFFECT_WIND: case GAME_EFFECT_NATURAL_FALLOFF: case GAME_EFFECT_FREE_AIM:
    case GAME_EFFECT_AUTHORED_EPISODES: case GAME_EFFECT_PHOBOS: case GAME_EFFECT_TUNED_MOVEMENT: case GAME_EFFECT_MONSTER_BLOOD:
    case GAME_EFFECT_RANDOM_PITCH: case GAME_EFFECT_SLIME_BARRELS: return 0;   /* (the pod is green all over) */
    /* Heretic's monsters burst where they stand (bandages, fire, magic) rather than fall: a body on joints
       would hide that art, and the gargoyle's tail and wings have no puppet. Their own frames, Varied at most. */
    case GAME_EFFECT_RAGDOLLS: return 0;
    }
    return 1;
}

extern boolean MenuActive, askforquit;
int Game_TakesText(void) { return MenuActive || askforquit || chatmodeon; }

/* Heretic's bar (with its gargoyles reaching up over the view) stays part of the one picture. */
int Game_StatusBarTop(void) { return 0; }
const char *Game_BorderFlat(void) { return "FLAT513"; }

/* Raven's full-screen lowering (r_things.c: 0 for the staff, 5 for the wand, 15 for the rest). */
extern int PSpriteSY[NUMWEAPONS];
float Game_FullScreenWeaponDrop(void)
{
    int weapon = players[displayplayer].readyweapon;
    if (viewheight != SCREENHEIGHT || weapon < 0 || weapon >= NUMWEAPONS) return 0;
    return (float)PSpriteSY[weapon] / FRACUNIT;
}

/* Slow motion is free in Heretic: no meter, no shootslide. */
int Game_SlowRules(void) { return 0; }
int Game_SlowCosts(void) { return 0; }
int Game_SlowLeft(void) { return 1; }
int Game_SlowAsked(void) { return 0; }
void Game_SlowHand(int slow) { (void)slow; }
void Game_SlowClock(double scale) { (void)scale; }
void Game_SlowFree(int free) { (void)free; }
int Game_SlowGlass(int *fill, int *most, int *flowing) { (void)fill; (void)most; (void)flowing; return 0; }

/* The Torch (P_PlayerThink) sets colormaps 1 (brightest) to 7, wandering
   between them; running out it blinks to 0, which puts the flame out. */
int Game_Torch(float *flame)
{
    const player_t *player = &players[displayplayer];
    int map = player->fixedcolormap;
    *flame = 0;
    if (!player->powers[pw_infrared] || map < 0 || map > 7) return 0;
    *flame = map ? 1 - 0.06f * (map - 1) : 0;
    return 1;
}

/* Heretic's currents (P_PlayerInSpecialSector): Scroll_East 20-24, North 25-29,
   South 30-34, West 35-39, slow to fast, and Scroll_EastLavaDamage 4. Its own
   renderer (R_DrawPlanes) moves only the east ones and the lava, a texel every
   two tics doubling with each step of speed; here every current flows the way it
   pushes, its water turned so the wave crests (FLTFLWW, drawn for the east) lie
   across it. The east ones and the lava keep those speeds. The others never moved
   on screen, so their speeds were picked for the push alone and ran fast once
   drawn (the user): they flow a step slower, at half. */
int Game_FlatScroll(int sector, int tic, int *turns, int *moved)
{
    static const int quarter[4] = { 0, 1, 3, 2 };   /* east, north, south, west */
    int special, shift;
    unsigned step;
    *turns = *moved = 0;
    if (sector < 0 || sector >= numsectors) return 0;
    special = sectors[sector].special;
    if (special == 4) { *turns = 0; shift = 3; }
    else if (special >= 20 && special <= 39) { *turns = quarter[(special - 20) / 5]; shift = (special - 20) % 5; }
    else return 0;
    step = (unsigned)tic >> 1 << shift;
    if (*turns) step >>= 1;
    *moved = (int)(step & 63);   /* flats repeat every 64 texels */
    return 1;
}

/* The sun stands where the sky paints it (most of Heretic's skies glow low
   on the horizon), sunlit stone stands out from the shade, the light takes
   the sky's colour (grey, hell red, night blue), and distance fades into it. */
void Game_Sun(game_sun *sun)
{
    *sun = (game_sun){ 1, 0.4f, 0.3f, 0.6f, 1 };
    /* Under the sea (Game_UnderSea) the light comes down through the water:
       softer, all in the water's colour, and no haze inside: the dome holds air. */
    if (Game_UnderSea()) *sun = (game_sun){ 1, 0.25f, 0.2f, 1.0f, 0 };
}

void Game_SetPhobos(int on) { (void)on; }
void Game_SetAuthored(int on) { (void)on; }
void Game_SetAiTiming(uint64_t (*clock)(void)) { (void)clock; }
game_ai_timing Game_TakeAiTiming(void) { return (game_ai_timing){0}; }
int Game_AiActive(void) { return 0; }
void Game_SetWeather(int choice) { (void)choice; }
extern unsigned climateseed;
unsigned Game_ClimateSeed(void) { return climateseed; }
int Game_NukageRain(void) { return 0; }
void Game_SetPhobosRules(int player, int enemies, int air, int recoil) { (void)player; (void)enemies; (void)air; (void)recoil; }
int Game_Phobos(void) { return 0; }
/* The Dome of D'Sparil: "a crystal dome overhead where the sky should be"
   (E2TEXT), on the sea floor of E2END. By the episode, not the sky: the DOS
   WAD gives E5's swamp the same SKY3. */
int Game_UnderSea(void) { return gameepisode == 3; }
/* Faint shafts over open ground, by episode: under the sea the light through the water
   (E3); the others none until judged in game. */
float Game_OpenGroundRays(void) { return gameepisode == 3 ? 0.2f : 0.0f; }
float Game_PhobosGravity(void) { return 1.49e-4f; }
void Game_WorldShift(float *dx, float *dy, float *dz) { *dx = *dy = *dz = 0; }
int Game_Carried(const struct mobj_s *thing) { (void)thing; return 0; }
int Game_WorldWraps(void) { return 0; }
int Game_WorldRenewed(void) { return 0; }
int Game_FloorsAbove(void) { return 0; }
int Game_FloorsBelow(void) { return 0; }
int Game_Storey(int sector, float *storey, float *bottom) { (void)sector; (void)storey; (void)bottom; return 0; }
int Game_LibraryEyes(float *lids, float *black) { *lids = *black = 0; return 0; }
int Game_LibraryYawns(void) { return 0; }
const char *Game_LibraryNote(void) { return ""; }
int Game_LibraryAim(float corners[4][3], int *read) { (void)corners; *read = 0; return 0; }
int Game_LibraryPage(char *lines, char *marks) { (void)lines; (void)marks; return 0; }
const char *Game_LibrarySays(const struct mobj_s *thing, double seconds, float *shown) { (void)thing; (void)seconds; *shown = 0; return 0; }
float Game_LibraryRinging(void) { return 0; }
int Game_LibraryKnocks(void) { return 0; }
float Game_LibraryFallSpeed(void) { return 0; }
int Game_InLibrary(void) { return 0; }
int Game_StockMap(void) { return 0; }
int Game_Sleeper(float x, float y, float near, float far, unsigned pick, game_sleeper *out)
{ (void)x; (void)y; (void)near; (void)far; (void)pick; (void)out; return 0; }
float Game_LibraryChasm(float *side) { *side = 0; return 0; }
float Game_LibraryTired(void) { return 0; }
int Game_LibraryFall(float speed[3]) { (void)speed; return 0; }
int Game_LibraryFigures(game_figure *out, int most, double seconds) { (void)out; (void)most; (void)seconds; return 0; }
int Game_ThingAsleep(const struct mobj_s *thing) { (void)thing; return 0; }
float Game_Air(int sector) { (void)sector; return 1; }
void Game_Glass(int line, int whole) { (void)line; (void)whole; }
int Game_Vents(game_vent *vents, int most) { (void)vents; (void)most; return 0; }
int Game_Adrift(const struct mobj_s *thing) { (void)thing; return 0; }
float Game_Draft(const struct mobj_s *thing, float way[3]) { (void)thing; (void)way; return 0; }
int Game_Tumble(const struct mobj_s *thing, float fraction, float up[3]) { (void)thing; (void)fraction; (void)up; return 0; }
int Game_Kneeling(const struct mobj_s *thing) { (void)thing; return 0; }
void Game_KneelForTest(struct mobj_s *thing) { (void)thing; }
float Game_Crouch(const struct mobj_s *thing) { (void)thing; return 0; }
float Game_Hang(const struct mobj_s *thing, float fraction) { (void)thing; (void)fraction; return 0; }
float Game_Swept(const struct mobj_s *thing, float fraction, float *dx, float *dy) { (void)thing; (void)fraction; (void)dx; (void)dy; return 0; }
float Game_SweptDead(const struct mobj_s *thing, float fraction, float *dx, float *dy, float *up) { (void)thing; (void)fraction; (void)dx; (void)dy; (void)up; return 0; }
int Game_Sliding(const struct mobj_s *thing) { (void)thing; return 0; }
float Game_SlideView(int player, float fraction) { (void)player; (void)fraction; return 0; }
int Game_Kick(int player, int *frame, float *dip) { (void)player; (void)frame; (void)dip; return 0; }
int Game_HeadStrikes(float x, float y, float z, float radius, int player) { (void)x; (void)y; (void)z; (void)radius; (void)player; return 0; }
int Game_DrawAngle(const struct mobj_s *thing, unsigned *angle) { (void)thing; (void)angle; return 0; }
unsigned Game_SweptFacing(const struct mobj_s *thing) { return ((const mobj_t *)thing)->angle; }
float Game_SweptRoll(const struct mobj_s *thing) { (void)thing; return 0; }
int Game_WalkingShot(const struct mobj_s *thing, unsigned *heading) { (void)thing; (void)heading; return 0; }
int Game_Lean(const struct mobj_s *thing, float *dx, float *dy) { (void)thing; (void)dx; (void)dy; return 0; }
int Game_StrideLegs(const struct mobj_s *thing) { (void)thing; return 0; }
float Game_LookKick(void) { return 0; }
int Game_ViewFlipped(void) { return 0; }
void Game_FlipView(void) {}
int Game_BootsUpside(void) { return 0; }
void Game_BootsRolled(int over) { (void)over; }
int Game_ModeChanged(void) { return 0; }

/* Heretic's maps keep the light they were made with. */
/* No authored episodes: Heretic keeps its derived look. */
void Game_Mood(int episode, int map, game_mood *mood) { (void)episode; (void)map; (void)mood; }
const char *Game_AuthoredInfo(int episode, int map, size_t *length, const char **file)
{
    (void)episode; (void)map; (void)length;
    if (file) *file = NULL;
    return NULL;
}
int Game_BrokenWindows(int episode, int map, game_spot *spots, int max) { (void)episode; (void)map; (void)spots; (void)max; return 0; }
int Game_Courtyards(int episode, int map, int *sectors, int max) { (void)episode; (void)map; (void)sectors; (void)max; return 0; }

/* Heretic's pools are clear and still: a fantasy mirror, not sewage. */
float Game_WaterClarity(void) { return 1; }

/* Heretic's palette has its own ramps, and its grey is mostly stone. */
int Game_SurfaceGloss(void) { return 1; }

/* No flashlight, and the Torch runs out: the hero light starts faint. */
int Game_HeroLight(void) { return 1; }

/* Specials 40-51 (P_XYMovement): east, north, south, west, each light,
   medium and strong, as windTab's 5, 10 and 25 thrust. */
int Game_SectorWind(int special, float *east, float *north)
{
    static const float speed[3] = { 40, 80, 200 };
    float s;
    *east = *north = 0;
    if (special < 40 || special > 51) return 0;
    s = speed[(special - 40) % 3];
    switch ((special - 40) / 3)
    {
    case 0: *east = s; break;
    case 1: *north = s; break;
    case 2: *north = -s; break;
    default: *east = -s; break;
    }
    return 1;
}

/* Trigger and switch, 8- and 16-unit steps (p_spec.c, p_switch.c). */
int Game_StairSpecial(int special)
{
    return special == 7 || special == 8 || special == 106 || special == 107;
}

/* Teleports (39, 97) and light changes leave the heights alone. */
int Game_SpecialMoves(int special)
{
    switch (special)
    {
    case 12: case 13: case 17: case 35: case 39: case 79: case 80: case 81: case 97: case 104: return 0;
    }
    return special != 0;
}

/* The chandeliers' candles, the serpent torches' flames and the glowing
   orbs over the key statues; wall torches and braziers are fullbright. */
int Game_DecorationLight(int sprite)
{
    switch (sprite)
    {
    case SPR_CHDL: case SPR_SRTC: case SPR_KGZB: case SPR_KGZG: case SPR_KGZY: return 1;
    default: return 0;
    }
}

game_decoration Game_Decoration(int sprite)
{
    switch (sprite)
    {
    case SPR_CHDL: return GAME_DECORATION_CANDLES;
    case SPR_SRTC: case SPR_KFR1: return GAME_DECORATION_TORCH;
    case SPR_WTRH: return GAME_DECORATION_SHORT_TORCH;
    default: return GAME_DECORATION_NONE;
    }
}

/* Heretic names its effects by their full lump names. */
int I_GetSfxLumpNum(sfxinfo_t *sfx)
{
    int lump;
    if (sfx->link) sfx = sfx->link;
    lump = W_CheckNumForName(sfx->name);
    return lump >= 0 ? lump : W_GetNumForName("gldhit");
}

void Game_SfxLoaded(int id, void *data)
{
    S_sfx[id].snd_ptr = data;
}

float Game_SoundCarry(int id) { (void)id; return 1; }

/* Heretic's traces aren't hooked yet: no near misses. */
void Game_TraceShots(game_shot_traced traced) { (void)traced; }
void Game_TraceShotsAlso(game_shot_traced traced) { (void)traced; }

/* FONTA, the menus' small font: FONTA_S, then '!' onward. Heretic draws
   it one pixel tighter than the patches are wide (MN_DrTextA). */
int Game_FontLump(int c)
{
    int start = W_CheckNumForName("FONTA_S"), end = W_CheckNumForName("FONTA_E");
    int lump = start + 1 + c - '!';
    return start >= 0 && end > lump && c >= '!' ? lump : -1;
}

int Game_FontSpacing(void) { return -1; }

void Game_GiveAllKeys(void)
{
    for (int k = 0; k < NUMKEYS; ++k) players[consoleplayer].keys[k] = true;
}

int Game_MenuSound(game_menu_sound sound)
{
    switch (sound)
    {
    case GAME_MENU_MOVE: return sfx_switch;
    case GAME_MENU_DENY: return sfx_plroof;
    case GAME_MENU_CHANGE: return sfx_stnmov;
    case GAME_MENU_OPEN: return sfx_dorcls;
    case GAME_MENU_CLOSE: return sfx_dorcls;
    }
    return sfx_None;
}
int Game_StartLift(int tag)
{
    line_t line = {0};
    line.tag = (short)tag;
    return tag ? EV_DoPlat(&line, perpetualRaise, 0) : 0;
}
int Game_StartCrusher(int tag)
{
    line_t line = {0};
    line.tag = (short)tag;
    return tag ? EV_DoCeiling(&line, fastCrushAndRaise) : 0;
}
