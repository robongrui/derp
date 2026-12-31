// The sky a map-info lump names for a level (g_mapsky.c).
#ifndef __G_MAPSKY__
#define __G_MAPSKY__

// The sky texture the loaded WADs' UMAPINFO, ZMAPINFO, MAPINFO or EMAPINFO
// name for this level (its own entry, else their default map's), or -1 when
// none does or the texture isn't there.
int G_MapSkyTexture (int episode, int map);

#endif
