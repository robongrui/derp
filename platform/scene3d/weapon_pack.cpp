/* The held weapon's true shape (PLAN-weapon-models.md): an optional pack, made from models
   of id's weapon frames, that stands in for the normals and gloss the relit weapon guesses
   from the painted sprite (weapon_lighting.h). The sprite itself stays the WAD's: the pack
   holds none of its colours, only what each texel's surface faces, how polished it is and
   what it is made of, which says where the art's green paint goes.

   The pack is a folder: -weaponpack <dir>, else weapon-pack beside the program. shapes.txt
   lists "<LUMP> <hash>" a line, the hash (FNV-1a, hex) of the WAD lump the frame was made
   for, and "PLAYPAL <hash>" for the palette its repainting is meant for. <LUMP>.png is the
   sprite's size, RGBA: normal x and y (128 = 0, y down), gloss, and 255 less the texel's
   WeaponPaint (0: nothing there). A frame stands in only while the lump in play is that same
   artwork, so a PWAD's own weapon always shows as its author drew it. */
#include "internal.h"

namespace doom3d {
namespace {
enum WeaponPaint { PAINT_AS_IS, PAINT_METAL, PAINT_WOOD, PAINT_PLASTIC, PAINT_SKIN };
struct Shape { int width=0,height=0; std::vector<byte> texels; };
std::string packFolder;
std::map<std::string,unsigned> packFrames;          // lump name, hash of its artwork
std::map<int,std::unique_ptr<Shape>> packShapes;    // by lump; null: no frame for it
bool packRead=false;

void readPack() {
    packRead=true;
    int arg=M_CheckParm((char*)"-weaponpack");
    if(arg&&arg+1<myargc) packFolder=myargv[arg+1];
    else {const char *base=SDL_GetBasePath();packFolder=std::string(base?base:"./")+"weapon-pack";}
    FILE *list=fopen((packFolder+"/shapes.txt").c_str(),"r");
    if(!list) return;
    char name[16];unsigned hash;
    while(fscanf(list,"%15s %x",name,&hash)==2) packFrames[name]=hash;
    fclose(list);
    printf("Weapon pack: %zu frames from %s\n",packFrames.size()-packFrames.count("PLAYPAL"),packFolder.c_str());
}
unsigned hashOf(const byte *data,int length) {
    unsigned hash=2166136261u;
    for(int i=0;i<length;++i) hash=(hash^data[i])*16777619u;
    return hash;
}
std::unique_ptr<Shape> loadShape(int lump,int w,int h) {
    char name[9];memcpy(name,lumpinfo[lump].name,8);name[8]=0;
    auto found=packFrames.find(name);
    if(found==packFrames.end()||hashOf((const byte*)W_CacheLumpNum(lump,PU_CACHE),W_LumpLength(lump))!=found->second) return nullptr;
    SDL_Surface *loaded=SDL_LoadPNG((packFolder+"/"+name+".png").c_str());
    SDL_Surface *surface=loaded?SDL_ConvertSurface(loaded,SDL_PIXELFORMAT_RGBA32):nullptr;
    SDL_DestroySurface(loaded);
    if(!surface||surface->w!=w||surface->h!=h) {
        if(surface) SDL_DestroySurface(surface);
        printf("Weapon pack: %s.png is missing or not the sprite's size\n",name);
        return nullptr;
    }
    auto shape=std::make_unique<Shape>();
    shape->width=w;shape->height=h;shape->texels.resize((size_t)w*h*4);
    for(int y=0;y<h;++y) memcpy(&shape->texels[(size_t)y*w*4],(const byte*)surface->pixels+(size_t)y*surface->pitch,(size_t)w*4);
    SDL_DestroySurface(surface);
    return shape;
}
// Where each palette entry goes by what the texel is made of: id's green paint to grey on
// metal, brown on wood and skin, tan on the plasma gun's slats, each at its own brightness; on
// skin the painted highlights also draw back, as the light now makes its own.
const byte *repaint(int paint) {
    static byte table[5][256];static bool made=false;
    if(!made) {
        made=true;
        const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
        auto known=packFrames.find("PLAYPAL");
        bool stock=known!=packFrames.end()&&hashOf(palette,768)==known->second;
        auto luma=[&](int k){return 0.299f*palette[k*3]+0.587f*palette[k*3+1]+0.114f*palette[k*3+2];};
        auto green=[&](int k){const byte *c=palette+k*3;return c[1]>c[0]&&c[1]>c[2]&&luma(k)>4;};
        auto olive=[&](int k){const byte *c=palette+k*3;return luma(k)>4&&c[1]>0.8f*c[0]&&c[2]<0.8f*c[1];};
        std::vector<int> grey={0,8,7,6,5},brown={0,2,1},tan,skin;
        for(int k=80;k<112;++k) grey.push_back(k);
        for(int k=48;k<80;++k) {brown.push_back(k);skin.push_back(k);}
        for(int k=128;k<152;++k) if(!green(k)) tan.push_back(k);
        auto nearest=[&](const std::vector<int> &ramp,int k) {
            int best=ramp[0];
            for(int r:ramp) if(std::abs(luma(r)-luma(k))<std::abs(luma(best)-luma(k))) best=r;
            return (byte)best;
        };
        for(int k=0;k<256;++k) {
            for(auto &row:table) row[k]=(byte)k;
            if(!stock) continue;
            if(olive(k)) table[PAINT_METAL][k]=nearest(grey,k);
            if(green(k)) {table[PAINT_WOOD][k]=table[PAINT_SKIN][k]=nearest(brown,k);table[PAINT_PLASTIC][k]=nearest(tan,k);}
            if(k>=208&&k<224) table[PAINT_SKIN][k]=nearest(skin,k);
            int held=table[PAINT_SKIN][k];
            if(held>=48&&held<57) table[PAINT_SKIN][k]=(byte)std::lround(57-(57-held)*0.4f);
        }
    }
    return table[paint];
}
} // namespace

bool weaponPackShape(int lump,int w,int h,const WeaponMaterialFrame *frame,doom_weapon_maps &maps) {
    if(!packRead) readPack();
    if(packFrames.empty()) return false;
    auto found=packShapes.find(lump);
    if(found==packShapes.end()) found=packShapes.emplace(lump,loadShape(lump,w,h)).first;
    const Shape *shape=found->second.get();
    if(!shape||shape->width!=w||shape->height!=h) return false;
    for(size_t i=0,n=(size_t)w*h;i<n;++i) {
        const byte *t=&shape->texels[i*4];
        if(!t[3]||!maps.pixels[2*i+1]) continue;
        maps.normals[2*i]=t[0];maps.normals[2*i+1]=t[1];
        // What glows keeps its paint and has no polish (weapon_materials.cpp).
        if(frame&&frame->materials[i]==GAME_WM_GLOW) continue;
        maps.gloss[i]=t[2];
        maps.pixels[2*i]=repaint(std::clamp(255-t[3],0,4))[maps.pixels[2*i]];
    }
    return true;
}
} // namespace doom3d
