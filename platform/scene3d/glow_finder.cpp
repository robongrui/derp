/* Light in artwork no name list knows. The glow masks (images.cpp) start
   from the names in emissive.h; a PWAD that paints its own lamps under its
   own names, or builds walls from lamp patches, got none of their light
   (Back to Saturn X). Two rules here, both for a PWAD's own art only, so the
   stock textures keep the masks that were checked by hand:

   - A wall built from a patch a name list knows (BTSX's ZESSL137, a bronze
     wall with LITE3RED set in) glows where that patch shows, by its kind.
   - Settings::glowFinder: artwork that looks like a light fixture glows as
     a lamp. Tested on both BTSX episodes against the stock IWADs, whose
     poison signs, skull walls and pale bricks are what it must not take. */
#include <cctype>
#include "internal.h"
#include "../game_materials.h"

namespace doom3d {
namespace {
// A texel a painted lamp is made of: bright, and coloured or near white.
bool lampTexel(const byte *rgb) {
    int hi=std::max({rgb[0],rgb[1],rgb[2]}),lo=std::min({rgb[0],rgb[1],rgb[2]});
    return hi>=176&&(hi-lo>=64||lo>=184);
}
// Marks the 4-connected blobs of at least minTexels set texels; returns how many texels they hold.
size_t blobs(const std::vector<char> &set,int w,int h,int minTexels,std::vector<char> &kept) {
    kept.assign(set.size(),0);
    std::vector<char> seen(set.size(),0);
    std::vector<int> stack,blob;
    size_t total=0;
    for(int start=0;start<w*h;++start) {
        if(!set[start]||seen[start])continue;
        blob.clear();stack.assign(1,start);seen[start]=1;
        while(!stack.empty()) {
            int i=stack.back();stack.pop_back();blob.push_back(i);
            int x=i%w,y=i/w;
            for(int j:{x>0?i-1:-1,x+1<w?i+1:-1,y>0?i-w:-1,y+1<h?i+w:-1})
                if(j>=0&&set[j]&&!seen[j]) {seen[j]=1;stack.push_back(j);}
        }
        if((int)blob.size()<minTexels)continue;
        for(int i:blob)kept[i]=1;
        total+=blob.size();
    }
    return total;
}
}

bool customWallArt(int texture) {
    for(int n=0,count=R_TexturePatchCount(texture);n<count;++n)
        if(!W_LumpIsStockArt(R_TexturePatchLump(texture,n)))return true;
    return false;
}
bool customFlatArt(int lump) {return !W_LumpIsStockArt(lump);}

void keepBlocks(std::vector<byte> &mask,int w,int h,int minTexels) {
    std::vector<char> set(mask.size()),kept;
    for(size_t i=0;i<mask.size();++i)set[i]=mask[i]!=0;
    blobs(set,w,h,minTexels,kept);
    for(size_t i=0;i<mask.size();++i)if(!kept[i])mask[i]=0;
}

bool lampPatchMask(int texture,int w,int h,const byte *pixels,const byte *palette,std::vector<byte> &mask) {
    int count=R_TexturePatchCount(texture);
    std::vector<int> kinds(count,DOOM_EMISSIVE_NONE);
    bool any=false;
    for(int n=0;n<count;++n) {
        char name[9];memcpy(name,lumpinfo[R_TexturePatchLump(texture,n)].name,8);name[8]=0;
        for(char &c:name)c=(char)toupper((unsigned char)c);
        int kind=Game_GlowKind(name,0);
        // A switch's lamp patch lights only on a switch: elsewhere it is a plate with a lamp painted out.
        if(kind==DOOM_EMISSIVE_SWITCH)kind=DOOM_EMISSIVE_NONE;
        if(kind==DOOM_EMISSIVE_LAMP&&doom_key_door(name))kind=DOOM_EMISSIVE_KEY;
        kinds[n]=kind;any|=kind!=DOOM_EMISSIVE_NONE;
    }
    if(!any)return false;
    std::vector<short> sources((size_t)w*h);
    R_TextureSources(texture,sources.data());
    bool glows=false;
    for(size_t i=0;i<mask.size();++i) {
        int n=sources[i];
        if(n<0||!pixels[2*i+1]||kinds[n]==DOOM_EMISSIVE_NONE)continue;
        mask[i]=doom_emissive_pixel(kinds[n],palette+pixels[2*i]*3,pixels[2*i+1]);
        glows|=mask[i]!=0;
    }
    return glows;
}

bool paintedLampMask(int w,int h,const byte *pixels,const byte *palette,std::vector<byte> &mask) {
    size_t n=(size_t)w*h,covered=0;
    std::vector<char> lamp(n,0),kept;
    for(size_t i=0;i<n;++i) {
        if(!pixels[2*i+1])continue;
        ++covered;lamp[i]=lampTexel(palette+pixels[2*i]*3);
    }
    size_t lamps=std::count(lamp.begin(),lamp.end(),1);
    // Not a speck of light, and not artwork that is bright all over (marble, flesh, sky).
    if(!covered||lamps<covered*2/100||lamps>covered*8/10)return false;
    // Solid lamps: nine tenths of the bright texels lie in blobs of six or more.
    if(blobs(lamp,w,h,6,kept)*10<lamps*9)return false;
    // Set in a dark body: the rest of the artwork's middle brightness at most 0.4 of the
    // lamps', and the texels right around them at most 0.7 (a dark frame, not a fade).
    double lampSum=0,rimSum=0;size_t rims=0;
    std::vector<int> body;
    for(size_t i=0;i<n;++i) {
        if(!pixels[2*i+1])continue;
        const byte *c=palette+pixels[2*i]*3;int hi=std::max({c[0],c[1],c[2]});
        if(lamp[i]) {lampSum+=hi;continue;}
        body.push_back(hi);
        int x=(int)(i%w),y=(int)(i/w);
        if((x>0&&lamp[i-1])||(x+1<w&&lamp[i+1])||(y>0&&lamp[i-w])||(y+1<h&&lamp[i+w])) {rimSum+=hi;++rims;}
    }
    double lampMean=lampSum/lamps;
    std::nth_element(body.begin(),body.begin()+body.size()/2,body.end());
    if(!body.empty()&&body[body.size()/2]>0.4*lampMean)return false;
    if(rims&&rimSum/rims>0.7*lampMean)return false;
    bool glows=false;
    for(size_t i=0;i<n;++i) {
        if(!kept[i])continue;
        mask[i]=doom_emissive_pixel(DOOM_EMISSIVE_LAMP,palette+pixels[2*i]*3,pixels[2*i+1]);
        glows|=mask[i]!=0;
    }
    return glows;
}
}
