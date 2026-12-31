/* repainted.h: a WAD's pictures under the game WAD's names, told apart from
 * copies. Back to Saturn X ships copies of DOOM II's art in its own palette
 * (other index numbers, the same picture), so pictures are compared in
 * colour, each through its own WAD's PLAYPAL. */
#include "repainted.h"
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct { char name[9]; uint32_t pos, size; int flat; } lump;
typedef struct { FILE *file; lump *lumps; int count; unsigned char palette[768]; int has_palette; } wad;

static uint32_t little32(const unsigned char *p) { return p[0] | (uint32_t)p[1] << 8 | (uint32_t)p[2] << 16 | (uint32_t)p[3] << 24; }
static int little16(const unsigned char *p) { return (int16_t)(p[0] | p[1] << 8); }

static unsigned char *read_lump(wad *w, int i)
{
    unsigned char *data = malloc(w->lumps[i].size ? w->lumps[i].size : 1);
    if (!data) return NULL;
    if (fseek(w->file, (long)w->lumps[i].pos, SEEK_SET) || fread(data, 1, w->lumps[i].size, w->file) != w->lumps[i].size)
    {
        free(data);
        return NULL;
    }
    return data;
}

static int open_wad(const char *path, wad *w)
{
    unsigned char header[12], entry[16];
    memset(w, 0, sizeof(*w));
    w->file = fopen(path, "rb");
    if (!w->file) return 0;
    if (fread(header, 1, 12, w->file) != 12 || (memcmp(header, "IWAD", 4) && memcmp(header, "PWAD", 4))) return 0;
    if (fseek(w->file, 0, SEEK_END)) return 0;
    long length = ftell(w->file);
    uint32_t count = little32(header + 4), offset = little32(header + 8);
    if (!count || count > 100000 || (uint64_t)offset + (uint64_t)count * 16 > (uint64_t)length || fseek(w->file, offset, SEEK_SET)) return 0;
    w->lumps = calloc(count, sizeof(lump));
    if (!w->lumps) return 0;
    int flats = 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        if (fread(entry, 1, 16, w->file) != 16) return 0;
        lump *l = &w->lumps[i];
        l->pos = little32(entry);
        l->size = little32(entry + 4);
        if ((uint64_t)l->pos + l->size > (uint64_t)length) l->size = 0;
        for (int c = 0; c < 8 && entry[8 + c]; ++c)
            l->name[c] = (char)(entry[8 + c] >= 'a' && entry[8 + c] <= 'z' ? entry[8 + c] - 32 : entry[8 + c]);
        if (!strcmp(l->name, "F_START") || !strcmp(l->name, "FF_START")) flats = 1;
        else if (!strcmp(l->name, "F_END") || !strcmp(l->name, "FF_END")) flats = 0;
        else l->flat = flats && l->size == 4096;
    }
    w->count = (int)count;
    for (int i = w->count - 1; i >= 0; --i)
        if (!strcmp(w->lumps[i].name, "PLAYPAL") && w->lumps[i].size >= 768)
        {
            unsigned char *palette = read_lump(w, i);
            if (palette) { memcpy(w->palette, palette, 768); w->has_palette = 1; free(palette); }
            break;
        }
    return 1;
}

static void close_wad(wad *w)
{
    if (w->file) fclose(w->file);
    free(w->lumps);
}

/* A patch as width, height and index + coverage per texel (calloc'd); 0 if it is no patch. */
static int decode_patch(const unsigned char *data, uint32_t size, int *width, int *height, unsigned char **pixels)
{
    if (size < 8) return 0;
    int w = little16(data), h = little16(data + 2);
    if (w <= 0 || h <= 0 || w > 4096 || h > 4096 || 8 + 4 * (uint32_t)w > size) return 0;
    unsigned char *out = calloc((size_t)w * h, 2);
    if (!out) return 0;
    for (int x = 0; x < w; ++x)
    {
        uint32_t offset = little32(data + 8 + 4 * x);
        while (offset < size && data[offset] != 255)
        {
            if (offset + 4 > size) { free(out); return 0; }
            int top = data[offset], length = data[offset + 1];
            if (offset + 4 + length > size) { free(out); return 0; }
            for (int y = 0; y < length && top + y < h; ++y)
            {
                size_t texel = ((size_t)(top + y) * w + x) * 2;
                out[texel] = data[offset + 3 + y];
                out[texel + 1] = 1;
            }
            offset += length + 4;
        }
    }
    *width = w; *height = h; *pixels = out;
    return 1;
}

/* Mean colour difference of two index pictures (index + coverage pairs), per covered texel. */
static double colour_difference(const unsigned char *a, const unsigned char *pa, const unsigned char *b,
                                const unsigned char *pb, size_t texels, int paired)
{
    double sum = 0;
    size_t counted = 0;
    for (size_t i = 0; i < texels; ++i)
    {
        int ia = paired ? a[2 * i] : a[i], ib = paired ? b[2 * i] : b[i];
        if (paired && !a[2 * i + 1]) continue;
        const unsigned char *ca = pa + 3 * ia, *cb = pb + 3 * ib;
        sum += (abs(ca[0] - cb[0]) + abs(ca[1] - cb[1]) + abs(ca[2] - cb[2])) / 3.0;
        ++counted;
    }
    return counted ? sum / counted : 0;
}

static int find(const wad *w, const char *name, int flat)
{
    for (int i = w->count - 1; i >= 0; --i)
        if (w->lumps[i].flat == flat && !strcmp(w->lumps[i].name, name)) return i;
    return -1;
}

static int repainted(wad *game, int gi, wad *mod, int mi, const unsigned char *mod_palette)
{
    unsigned char *a = read_lump(mod, mi), *b = read_lump(game, gi);
    int result = 0;
    if (a && b)
    {
        if (mod->lumps[mi].flat)
            result = colour_difference(a, mod_palette, b, game->palette, 4096, 0) > 24;
        else
        {
            int wa, ha, wb, hb;
            unsigned char *pa = NULL, *pb = NULL;
            if (decode_patch(a, mod->lumps[mi].size, &wa, &ha, &pa) && decode_patch(b, game->lumps[gi].size, &wb, &hb, &pb))
            {
                size_t texels = (size_t)wa * ha;
                int same_shape = wa == wb && ha == hb;
                for (size_t i = 0; same_shape && i < texels; ++i) same_shape = pa[2 * i + 1] == pb[2 * i + 1];
                result = !same_shape || colour_difference(pa, mod_palette, pb, game->palette, texels, 1) > 24;
            }
            free(pa);
            free(pb);
        }
    }
    free(a);
    free(b);
    return result;
}

int Repainted_Count(const char *game_wad, const char *wad_path)
{
    wad game, mod;
    int count = 0;
    if (!open_wad(game_wad, &game) || !game.has_palette || !open_wad(wad_path, &mod))
    {
        close_wad(&game);
        return 0;
    }
    const unsigned char *mod_palette = mod.has_palette ? mod.palette : game.palette;
    /* The game WAD's wall patches: the names in its PNAMES. */
    int pnames = find(&game, "PNAMES", 0);
    unsigned char *names = pnames >= 0 ? read_lump(&game, pnames) : NULL;
    int name_count = names && game.lumps[pnames].size >= 4 ? (int)little32(names) : 0;
    if (names && 4 + (uint64_t)name_count * 8 > game.lumps[pnames].size) name_count = 0;
    for (int i = 0; i < mod.count; ++i)
    {
        const lump *l = &mod.lumps[i];
        if (!l->size || !strncmp(l->name, "SW1", 3) || !strncmp(l->name, "SW2", 3)) continue;   // switches
        /* A later lump of the same name and kind in this WAD replaces this one. */
        if (find(&mod, l->name, l->flat) != i) continue;
        int gi = -1;
        if (l->flat) gi = find(&game, l->name, 1);
        else
            for (int n = 0; n < name_count && gi < 0; ++n)
            {
                char patch[9] = {0};
                for (int c = 0; c < 8 && names[4 + 8 * n + c]; ++c)
                {
                    unsigned char ch = names[4 + 8 * n + c];
                    patch[c] = (char)(ch >= 'a' && ch <= 'z' ? ch - 32 : ch);
                }
                if (!strcmp(patch, l->name)) gi = find(&game, l->name, 0);
            }
        if (gi >= 0 && repainted(&game, gi, &mod, i, mod_palette)) ++count;
    }
    free(names);
    close_wad(&mod);
    close_wad(&game);
    return count;
}
