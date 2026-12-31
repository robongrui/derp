// The sky a map-info lump names for a level (g_mapsky.h).
//
// Only the sky is read, from the four formats mapsets ship: UMAPINFO
// (skytexture = "X"), ZDoom's MAPINFO and ZMAPINFO, old and new syntax
// (sky1 "X" 0 / sky1 = "X", 0), and Eternity's EMAPINFO ([MAP01] skyname = X).
// Freelook ports read these to swap in a tall sky (BTSX's SKY1TALL) that
// vanilla's SKY1 stands in for. Nothing else in the lumps is taken, and none
// of it touches the playsim: the sky is only drawn.

#include <stdio.h>
#include <string.h>
#include <ctype.h>
#include "i_compat.h"

#include "doomdef.h"
#include "doomstat.h"
#include "w_wad.h"
#include "i_system.h"
#include "z_zone.h"
#include "r_data.h"
#include "g_mapsky.h"

typedef struct
{
    const char *at, *end;
    char        text[64];
    boolean     quoted;
} reader_t;

// The next token: a quoted string, a run of word characters, or one of
// = , { } [ ]. Comments (//, /* */, ; and #) are skipped.
static boolean next_token (reader_t *r)
{
    for (;;)
    {
        while (r->at < r->end && isspace((unsigned char)*r->at)) r->at++;
        if (r->at >= r->end) return false;
        if (*r->at == ';' || *r->at == '#' || (*r->at == '/' && r->at + 1 < r->end && r->at[1] == '/'))
        {
            while (r->at < r->end && *r->at != '\n') r->at++;
            continue;
        }
        if (*r->at == '/' && r->at + 1 < r->end && r->at[1] == '*')
        {
            r->at += 2;
            while (r->at + 1 < r->end && !(r->at[0] == '*' && r->at[1] == '/')) r->at++;
            r->at += 2;
            continue;
        }
        break;
    }
    size_t n = 0;
    r->quoted = false;
    if (*r->at == '"')
    {
        r->quoted = true;
        r->at++;
        while (r->at < r->end && *r->at != '"')
        {
            if (n + 1 < sizeof(r->text)) r->text[n++] = *r->at;
            r->at++;
        }
        r->at++;
    }
    else if (strchr("=,{}[]", *r->at))
        r->text[n++] = *r->at++;
    else
        while (r->at < r->end && !isspace((unsigned char)*r->at) && !strchr("=,{}[]\";", *r->at))
        {
            if (n + 1 < sizeof(r->text)) r->text[n++] = *r->at;
            r->at++;
        }
    r->text[n] = 0;
    return true;
}

static boolean is_word (const reader_t *r, const char *word)
{
    return !r->quoted && !strcasecmp(r->text, word);
}

// The sky one lump names for the level (else for its default map) into
// sky / fallback, 9 bytes each.
static void read_lump (int lump, const char *level, char *sky, char *fallback)
{
    reader_t r;
    enum { NONE, DEFAULT, THIS_MAP, OTHER_MAP } current = NONE;
    r.at = W_CacheLumpNum(lump, PU_STATIC);
    r.end = r.at + W_LumpLength(lump);
    const char *start = r.at;

    while (next_token(&r))
    {
        if (is_word(&r, "[") || is_word(&r, "map"))
        {
            if (!next_token(&r)) break;
            current = !strcasecmp(r.text, level) ? THIS_MAP : OTHER_MAP;
        }
        else if (is_word(&r, "defaultmap") || is_word(&r, "adddefaultmap"))
            current = DEFAULT;
        else if (is_word(&r, "sky1") || is_word(&r, "skyname") || is_word(&r, "skytexture"))
        {
            if (!next_token(&r)) break;
            if (is_word(&r, "=") && !next_token(&r)) break;
            char *into = current == THIS_MAP ? sky : current == DEFAULT ? fallback : NULL;
            if (into && r.text[0])
            {
                strncpy(into, r.text, 8);
                into[8] = 0;
            }
        }
    }
    Z_ChangeTag((void *)start, PU_CACHE);
}

int G_MapSkyTexture (int episode, int map)
{
    static const char *lumps[] = { "UMAPINFO", "ZMAPINFO", "MAPINFO", "EMAPINFO" };
    char level[16];

    if (gamemode == commercial)
        snprintf(level, sizeof(level), "MAP%02d", map);
    else
        snprintf(level, sizeof(level), "E%dM%d", episode, map);

    // The last loaded first, whichever format: a mapset's MAPINFO beats a
    // UMAPINFO further down the load order.
    int found[4], count = 0;
    for (size_t i = 0; i < sizeof(lumps) / sizeof(*lumps); i++)
    {
        int lump = W_CheckNumForName((char *)lumps[i]);
        if (lump >= 0 && W_LumpLength(lump) > 0) found[count++] = lump;
    }
    while (count > 0)
    {
        int latest = 0;
        for (int i = 1; i < count; i++)
            if (found[i] > found[latest]) latest = i;
        char sky[9] = "", fallback[9] = "";
        read_lump(found[latest], level, sky, fallback);
        found[latest] = found[--count];
        int texture = sky[0] ? R_CheckTextureNumForName(sky) : -1;
        if (texture < 0 && fallback[0]) texture = R_CheckTextureNumForName(fallback);
        if (texture >= 0) return texture;
    }
    return -1;
}
