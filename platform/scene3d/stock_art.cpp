/* What the hand-made tables for id's drawings (sprite_eyes_stock.h, death_rigs_stock.h,
   gore_cuts_stock.h, skeletons_stock.h, skeletons3d_stock.h, kneel_frames_stock.h) are checked
   against. They key each drawing to a hash of its palette indices, so a replacement gets none.
   A mapset with its own palette (Back to Saturn X) ships id's drawings again, painted with
   other index numbers so they look the same in it: same size, same offsets, the very same
   pixels covered, but every hash missed, and each monster went to the fitters (ragdolls cut at
   guessed joints, a minute of skeleton fitting at load). Such a copy is checked as the IWAD's
   own drawing of that name; anything drawn differently still is not. */
#include "internal.h"
#include <string>
#include <unordered_map>

namespace doom3d {

namespace {
struct Original { int lump=-1; SpriteArt art; bool valid=false; char name[9]={}; };
std::unordered_map<std::string,Original> originals;   // by lump name: the first lump of that name (the IWAD's)
int originalsLumps=-1;                                // numlumps they were found for

const Original &originalOf(const char *name) {
    if(originalsLumps!=numlumps){originals.clear();originalsLumps=numlumps;}
    char key[9]={};
    for(int i=0;i<8&&name[i];++i)key[i]=(char)toupper((unsigned char)name[i]);
    auto found=originals.find(key);
    if(found!=originals.end())return found->second;
    Original &o=originals[key];
    for(int i=0;i<numlumps&&o.lump<0;++i) {
        int c=0;
        while(c<8&&toupper((unsigned char)lumpinfo[i].name[c])==(unsigned char)key[c]&&key[c])++c;
        if(c==8||(!key[c]&&!lumpinfo[i].name[c]))o.lump=i;
    }
    // id keeps a mirrored pair of views in one lump (POSSG2G8: view 2, flipped for view 8); a
    // mapset may split it into POSSG2 and POSSG8. The first view is that lump as stored.
    // Whichever loads first is id's: a split-out POSSG3 in the PWAD comes after the IWAD's POSSG3G7.
    if(strlen(key)==6)
        for(int i=0;i<numlumps&&i<(o.lump<0?numlumps:o.lump);++i)
            {
                int c=0;
                while(c<6&&toupper((unsigned char)lumpinfo[i].name[c])==(unsigned char)key[c])++c;
                if(c==6&&lumpinfo[i].name[6]&&lumpinfo[i].name[7]){o.lump=i;break;}
            }
    if(o.lump>=0){memcpy(o.name,lumpinfo[o.lump].name,8);o.name[8]=0;}
    if(o.lump>=0) {
        int size=W_LumpLength(o.lump);
        o.valid=!decodeSprite((const byte*)W_CacheLumpNum(o.lump,PU_CACHE),size,o.art);
    }
    return o;
}

// The IWAD's drawing this one is id's own copy of, or null.
const Original *matchOf(const char *name,int w,int h,const byte *pixels) {
    const Original &o=originalOf(name);
    if(!o.valid||o.art.w!=w||o.art.h!=h)return nullptr;
    const byte *stock=o.art.pixels.data();
    if(stock==pixels)return &o;
    for(size_t i=0;i<(size_t)w*h;++i)if((stock[2*i+1]!=0)!=(pixels[2*i+1]!=0))return nullptr;
    return &o;
}
}

const char *stockArtName(const char *name,int w,int h,const byte *pixels) {
    const Original *o=matchOf(name,w,h,pixels);
    return o?o->name:name;
}
const char *stockArtName(const char *name,const Image &image) {return stockArtName(name,image.width,image.height,image.pixels.data());}

const byte *stockArtPixels(const char *name,int w,int h,int left,int top,const byte *pixels) {
    const Original &o=originalOf(name);
    // Offsets aren't compared: BTSX re-centred half its copies by a few units, and those still went
    // to the fitter (a minute at MAP01's load). The hand-placed data is then off by that nudge.
    (void)left;(void)top;
    if(!o.valid||o.art.w!=w||o.art.h!=h)return pixels;
    const byte *stock=o.art.pixels.data();
    if(stock==pixels)return pixels;
    for(size_t i=0;i<(size_t)w*h;++i)if((stock[2*i+1]!=0)!=(pixels[2*i+1]!=0))return pixels;   // drawn differently
    return stock;
}
const byte *stockArtPixels(const Image &image) {
    if(image.spriteLump<0||image.spriteLump>=numlumps)return image.pixels.data();
    char name[9];memcpy(name,lumpinfo[image.spriteLump].name,8);name[8]=0;
    return stockArtPixels(name,image.width,image.height,image.left,image.top,image.pixels.data());
}

}
