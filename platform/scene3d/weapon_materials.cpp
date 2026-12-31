/* What the held weapon's artwork is made of (PLAN-weapon-materials.md): the game's
   table by palette index (Game_WeaponMaterials), resolved per texel at load, and what
   the frame's glowing texels give off: a spill of their light over the rest of the
   artwork (the hand around a burning blade), and a light into the room while they
   show on screen (weaponGlowLight, lights.cpp). Only the IWAD's own artwork: a mod's
   weapon keeps the automatic look (weapon_lighting.h). */
#include "internal.h"

namespace doom3d {
namespace {
std::unordered_map<int,WeaponMaterialFrame> frames;   // by sprite lump
bool asked=false;

// Glow spill: how far a glowing texel's light falls over the artwork around it, in texels.
constexpr int spillReach=24;

WeaponMaterialFrame build(int lump,int w,int h,const byte *pixels) {
    WeaponMaterialFrame frame;
    char name[9];memcpy(name,lumpinfo[lump].name,8);name[8]=0;
    unsigned char table[256];
    if(!W_LumpIsStockArt(lump)||!Game_WeaponMaterials(name,table))return frame;
    const size_t n=(size_t)w*h;
    frame.materials.assign(n,GAME_WM_AUTO);
    auto opaque=[&](size_t i){return pixels[2*i+1]!=0;};
    for(size_t i=0;i<n;++i)if(opaque(i))frame.materials[i]=table[pixels[2*i]];
    auto &m=frame.materials;
    // SKINLIKE: a run of it touching skin is skin (the arm's shadow), the rest leather.
    std::vector<int> stack,part;std::vector<byte> seen(n,0);
    for(size_t start=0;start<n;++start) {
        if(m[start]!=GAME_WM_SKINLIKE||seen[start])continue;
        bool skin=false;part.clear();stack.assign(1,(int)start);seen[start]=1;
        while(!stack.empty()) {
            int i=stack.back();stack.pop_back();part.push_back(i);
            int x=i%w,y=i/w;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
                int nx=x+dx,ny=y+dy;if(nx<0||ny<0||nx>=w||ny>=h)continue;
                int j=ny*w+nx;
                if(m[j]==GAME_WM_SKIN)skin=true;
                else if(m[j]==GAME_WM_SKINLIKE&&!seen[j]){seen[j]=1;stack.push_back(j);}
            }
        }
        for(int i:part)m[i]=skin?GAME_WM_SKIN:GAME_WM_LEATHER;
    }
    // GLOVED_*: the glove gripping the weapon, within a hand's reach of the skin walking
    // through the artwork; the metal beyond it.
    constexpr int reach=40;
    std::vector<int> distance(n,-1),queue;
    for(size_t i=0;i<n;++i)if(m[i]==GAME_WM_SKIN){distance[i]=0;queue.push_back((int)i);}
    for(size_t head=0;head<queue.size();++head) {
        int i=queue[head];if(distance[i]>=reach)continue;
        int x=i%w,y=i/w;
        const int step[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
        for(auto &s:step) {
            int nx=x+s[0],ny=y+s[1];if(nx<0||ny<0||nx>=w||ny>=h)continue;
            int j=ny*w+nx;
            if(opaque(j)&&distance[j]<0){distance[j]=distance[i]+1;queue.push_back(j);}
        }
    }
    for(size_t i=0;i<n;++i)if(m[i]==GAME_WM_GLOVED_IRON||m[i]==GAME_WM_GLOVED_STEEL)
        m[i]=distance[i]>=0?GAME_WM_LEATHER:m[i]==GAME_WM_GLOVED_IRON?GAME_WM_IRON:GAME_WM_STEEL;
    // The game's boxes: what the palette alone cannot tell, by hand.
    game_weapon_box boxes[16];
    for(int b=0,count=Game_WeaponMaterialBoxes(name,boxes,16);b<count;++b)
        for(int y=std::max(0,(int)boxes[b].y0);y<std::min(h,(int)boxes[b].y1);++y)
            for(int x=std::max(0,(int)boxes[b].x0);x<std::min(w,(int)boxes[b].x1);++x) {
                size_t i=(size_t)y*w+x;int p=pixels[2*i];
                if(opaque(i)&&p>=boxes[b].low&&p<=boxes[b].high)m[i]=boxes[b].material;
            }
    for(auto &v:m)if(v>=GAME_WM_COUNT)v=GAME_WM_AUTO;
    // Specks and slivers: a run of a surface material smaller than a few texels, or one lying
    // all along the outline (the artwork's soft edge, painted in whatever ramp was near: a
    // mace's rim in the arm's red-browns, a staff's in the gem's reds), takes the material it
    // lies on, the commonest round it. Left as it was, each speck shaded as its own material
    // and the edges glittered. Gems, glow and ice are small by nature and stay.
    auto keeps=[](int v){return v==GAME_WM_AUTO||v==GAME_WM_OUTLINE||v==GAME_WM_GLOW||v==GAME_WM_GEM||v==GAME_WM_ICE;};
    std::fill(seen.begin(),seen.end(),0);
    for(size_t start=0;start<n;++start) {
        if(!opaque(start)||seen[start]||keeps(m[start]))continue;
        int material=m[start],edge=0;int around[GAME_WM_COUNT]={};
        part.clear();stack.assign(1,(int)start);seen[start]=1;
        while(!stack.empty()) {
            int i=stack.back();stack.pop_back();part.push_back(i);
            int x=i%w,y=i/w;bool atEdge=false;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
                int nx=x+dx,ny=y+dy;
                if(nx<0||ny<0||nx>=w||ny>=h){atEdge=true;continue;}
                int j=ny*w+nx;
                if(!opaque(j)||m[j]==GAME_WM_OUTLINE){atEdge=true;continue;}
                if(m[j]==material){if(!seen[j]){seen[j]=1;stack.push_back(j);}}
                else if(m[j]<GAME_WM_COUNT&&!keeps(m[j]))++around[m[j]];
            }
            edge+=atEdge;
        }
        bool speck=part.size()<10,sliver=part.size()<400&&edge*10>=(int)part.size()*8;
        if(!speck&&!sliver)continue;
        int best=-1;
        for(int v=0;v<GAME_WM_COUNT;++v)if(around[v]>0&&(best<0||around[v]>around[best]))best=v;
        if(best>=0)for(int i:part)m[i]=(byte)best;
    }
    frame.active=true;

    // The glow: its paint's colour weighted by brightness, and in blocks of 8x8 texels
    // how much of it there is (the light it gives counts only the blocks on screen).
    const byte *palette=playpal();
    const int bw=(w+7)/8,bh=(h+7)/8;
    std::vector<float> blocks((size_t)bw*bh,0);
    double sum[3]={},weight=0;
    std::vector<float> glow(n,0);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        size_t i=(size_t)y*w+x;
        if(m[i]!=GAME_WM_GLOW)continue;
        const byte *c=palette+pixels[2*i]*3;
        float luma=(0.299f*c[0]+0.587f*c[1]+0.114f*c[2])/255.0f;
        glow[i]=luma;
        for(int k=0;k<3;++k)sum[k]+=c[k]/255.0*luma;
        weight+=luma;blocks[(size_t)(y/8)*bw+x/8]+=luma;
    }
    for(int by=0;by<bh;++by)for(int bx=0;bx<bw;++bx)
        if(float v=blocks[(size_t)by*bw+bx];v>0)frame.glowBlocks.push_back({(short)(bx*8+4),(short)(by*8+4),v});
    if(weight>0) {
        float most=(float)std::max({sum[0],sum[1],sum[2]});
        for(int k=0;k<3;++k)frame.glowColor[k]=most>0?(float)(sum[k]/most):1.0f;
        // Spill: the nearest glow's light, falling off over spillReach texels (a chamfer
        // distance through the air too: the flames lick past the hand's outline).
        std::vector<float> near(n,0);
        for(size_t i=0;i<n;++i)near[i]=glow[i];
        for(int pass=0;pass<2;++pass) {
            int s=pass?-1:1;
            for(int y=pass?h-1:0;y>=0&&y<h;y+=s)for(int x=pass?w-1:0;x>=0&&x<w;x+=s) {
                float &v=near[(size_t)y*w+x];
                auto from=[&](int nx,int ny,float cost){if(nx>=0&&ny>=0&&nx<w&&ny<h)v=std::max(v,near[(size_t)ny*w+nx]-cost);};
                from(x-s,y,1.0f/spillReach);from(x,y-s,1.0f/spillReach);
                from(x-s,y-s,1.4142f/spillReach);from(x+s,y-s,1.4142f/spillReach);
            }
        }
        frame.spill.assign(n,0);
        for(size_t i=0;i<n;++i)if(opaque(i)&&m[i]!=GAME_WM_GLOW&&near[i]>0)
            frame.spill[i]=(byte)std::lround(std::min(1.0f,near[i]*1.8f)*255);
        frame.glowing=true;
    }
    return frame;
}
}

const WeaponMaterialFrame *weaponMaterials(int lump,int w,int h,const byte *pixels) {
    if(!settings.weaponMaterials)return nullptr;
    auto found=frames.find(lump);
    if(found==frames.end())found=frames.emplace(lump,build(lump,w,h,pixels)).first;
    return found->second.active?&found->second:nullptr;
}

// The held weapon's glow lights the room (F4 "Weapon glow light"): from the glowing
// texels on screen, as bright as there are of them and they are bright (a flame's light
// grows with its size), from where they are on screen, a little ahead of the eye.
bool weaponGlowLight(const Uniforms &camera,float at[3],float &strength,float &radius,std::array<float,3> &color) {
    if(!settings.weaponMaterials||!settings.weaponGlowLight||!settings.weaponLighting||camera.effects[2]!=0)return false;
    player_t *player=&players[displayplayer];
    if(!player->mo||automapactive)return false;
    float light=0,sumX=0,sumY=0,rgb[3]={};
    const float base=viewwindowy+viewheight/2.0f-100+weaponDrop();
    const float bottom=(float)(viewwindowy+viewheight);
    for(int p=0;p<NUMPSPRITES;++p) {
        const pspdef_t &psp=player->psprites[p];if(!psp.state)continue;
        auto sf=sprites[psp.state->sprite].spriteframes[psp.state->frame&FF_FRAMEMASK];
        int lump=firstspritelump+sf.lump[0];
        const Image &image=lumpImage(lump,false);
        const WeaponMaterialFrame *frame=weaponMaterials(lump,image.width,image.height,image.pixels.data());
        if(!frame||!frame->glowing)continue;
        float x=units(psp.sx)-image.left,y=base+units(psp.sy)-image.top;
        float here=0;
        for(const WeaponGlowBlock &block:frame->glowBlocks) {
            float bx=sf.flip[0]?x+image.width-block.x:x+block.x,by=y+block.y;
            if(by>=bottom||bx<0||bx>=320)continue;
            here+=block.light;sumX+=block.light*bx;sumY+=block.light*by;
        }
        for(int c=0;c<3;++c)rgb[c]+=frame->glowColor[c]*here;
        light+=here;
    }
    if(light<=0)return false;
    // light: the glow's texels on screen by their brightness. A charged axe's rim or the
    // Bloodscourge's crown (100-200) gives a faint light, Quietus at rest or the lightning
    // held in the Mage's hands (250-400) a steady one, a weapon firing (800-2000: Quietus's
    // swing, the Firestorm, the Wraithverge's spirits) flares to 0.6 of the Torch's (lights.cpp).
    strength=std::min(0.6f,light/1600.0f);
    if(strength<0.02f)return false;
    radius=128+384*strength;
    // Its colour paled a third of the way to white, as firelight on stone (the Torch's, halfway).
    float most=std::max({rgb[0],rgb[1],rgb[2]});
    for(int c=0;c<3;++c)color[c]=0.33f+0.67f*(most>0?rgb[c]/most:1.0f);
    // Placed where the glow shows: its screen position turned into a point twelve units
    // ahead, kept off the eye so its shadows fall away from the view.
    float sx=(sumX/light-160)/160,sy=(sumY/light-100)/100;
    for(int c=0;c<3;++c)at[c]=camera.eye[c]+camera.forward[c]*12+camera.right[c]*sx*14-camera.up[c]*sy*9;
    return true;
}
} // namespace doom3d
