/* Open space recreated (Sky depth on a sky sky_planet.cpp marks as space, sky/space.glsl):
   the painting's band ended about 53 degrees up and seamed overhead, so space is drawn
   whole on the sphere from noise, and the painting gives only what makes it this sky:
   its nebula's colours from darkest to brightest (32 steps, the painted planet, moon and
   stars left out of them), its stars' colour, how starry it is and how much it varies.
   Into sky_layers.cpp's layers texture, 64x1.

   Episode 2's skies stand a black rock ridge along their foot (sky/ridge.glsl): the painted rock
   kept, the space above it recreated. Their texture is w x (h+2): row 0 the colours as above (of
   the sky above the ridge only), row 1 the ridge's crest row per column (R) and how bright the
   glow just above it is painted there (G), then the painting's rows, alpha 255 on the rock. The
   crest is read from SKY2TALL, the one of the three whose rock stands plain against black: the
   rock is the same in all three, and under the red sky it is lit red, which no edge finder told
   from the sky. */
#include "sky_paint.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>

extern "C" int R_CheckTextureNumForName(char *name);

namespace doom3d {

namespace {
float luma(const SkyRgb &c) {return (0.3f*c.r+0.59f*c.g+0.11f*c.b)/255.0f;}

// A box mean over (2r+1)^2 texels, wrapping left to right, clamped top and bottom.
std::vector<SkyRgb> boxBlur(const std::vector<SkyRgb> &in,int w,int h,int r) {
    std::vector<SkyRgb> across(in.size()),out(in.size());
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        SkyRgb s{0,0,0};
        for(int d=-r;d<=r;++d){const SkyRgb &c=in[y*w+((x+d)%w+w)%w];s.r+=c.r;s.g+=c.g;s.b+=c.b;}
        float n=2.0f*r+1;across[y*w+x]={s.r/n,s.g/n,s.b/n};
    }
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        SkyRgb s{0,0,0};
        for(int d=-r;d<=r;++d){const SkyRgb &c=across[std::clamp(y+d,0,h-1)*w+x];s.r+=c.r;s.g+=c.g;s.b+=c.b;}
        float n=2.0f*r+1;out[y*w+x]={s.r/n,s.g/n,s.b/n};
    }
    return out;
}
}


namespace {
// The ridge's crest per column: the first row from the bottom up that is no longer rock (grey
// or near black), on SKY2TALL; empty where that painting isn't BTSX's.
const std::vector<int> &ridgeCrest() {
    static std::vector<int> crest;static bool read=false;
    if(read)return crest;
    read=true;
    int texture=R_CheckTextureNumForName((char*)"SKY2TALL");
    if(texture<0)return crest;
    const Image &image=wallImage(texture);
    const int w=image.width,h=image.height;
    if(w!=1024||h!=240||image.pixels.size()<(size_t)w*h*2)return crest;
    uint32_t v=0x811C9DC5u;
    for(size_t i=0;i<(size_t)w*h;++i)v=(v^image.pixels[2*i])*0x01000193u;
    if(v!=0x2140E7FEu)return crest;
    const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    crest.assign(w,h);
    for(int x=0;x<w;++x) {
        int y=h-1;
        for(;y>0;--y) {
            const byte *c=palette+3*image.pixels[2*((size_t)y*w+x)];
            float hi=std::max({c[0],c[1],c[2]})/255.0f,lo=std::min({c[0],c[1],c[2]})/255.0f;
            float sat=hi>0?(hi-lo)/hi:0;
            if(!((sat<0.45f&&hi<0.75f)||hi<0.07f))break;
        }
        crest[x]=y+1;
    }
    return crest;
}
struct RidgeGlow { std::vector<float> glow; int peak=0; };
// How bright the glow is painted just above the crest, per column (peak 1), and its brightest
// stretch, for the sky now.
const RidgeGlow &ridgeGlow() {
    static std::unordered_map<int,RidgeGlow> bySky;
    auto found=bySky.find(skytexture);
    if(found!=bySky.end())return found->second;
    RidgeGlow &g=bySky[skytexture];
    const std::vector<int> &crest=ridgeCrest();
    const Image &image=wallImage(skytexture);
    if(crest.empty()||image.width!=1024)return g;
    const int w=image.width;
    const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    g.glow.assign(w,0);
    float top=0;
    for(int x=0;x<w;++x) {
        float sum=0;int n=0;
        for(int y=std::max(0,crest[x]-6);y<crest[x];++y) {
            const byte *c=palette+3*image.pixels[2*((size_t)y*w+x)];
            sum+=(0.3f*c[0]+0.59f*c[1]+0.11f*c[2])/255.0f;++n;
        }
        g.glow[x]=n?sum/n:0;top=std::max(top,g.glow[x]);
    }
    // Smoothed along the ridge (a texel's own column read as vertical slabs up the sky), then peak 1.
    for(int pass=0;pass<3;++pass) {
        std::vector<float> smooth(w);
        for(int x=0;x<w;++x){float s=0;for(int d=-6;d<=6;++d)s+=g.glow[(x+d+w)%w];smooth[x]=s/13;}
        g.glow.swap(smooth);
    }
    top=0;for(float v:g.glow)top=std::max(top,v);
    float best=-1;
    for(int x=0;x<w;++x) {
        if(top>0)g.glow[x]/=top;
        float s=0;for(int d=-8;d<=8;++d)s+=g.glow[(x+d+w)%w];
        if(s>best){best=s;g.peak=x;}
    }
    return g;
}
}

int skyRidgeGlowColumn() {return ridgeGlow().peak;}
const std::vector<int> &skyRidgeCrest() {return ridgeCrest();}

// planet: the disc (cx, cy, rx, ry) and moon (x, y, r) in texels, the fill's radius in planet
// radii and its donor shift in columns; stats gets how starry it is, how much its nebula varies
// against its brightness, and its mean brightness.
std::vector<byte> bakeSpace(const SkyImage &s,const float planet[4],const float moon[3],float fillRadius,int donor,bool ridge,float stats[3],int &texW,int &texH) {
    const int w=s.w,h=s.h;
    std::vector<SkyRgb> rgb=s.rgb;
    const std::vector<int> *crest=ridge&&(int)ridgeCrest().size()==w?&ridgeCrest():nullptr;
    // Above the ridge, and above its glow too: lava-lit rows in the colours made orange clouds of a
    // black starry sky.
    auto sky=[&](int x,int y){return !crest||y<(*crest)[x]-45;};
    // The planet and moon out first: the sky a few hundred texels along in their place.
    if(fillRadius>0)for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float dx=x+0.5f-planet[0];dx-=w*std::floor(dx/w+0.5f);
        float dp=std::hypot(dx/planet[2],(y+0.5f-planet[1])/planet[3]);
        float mx=x+0.5f-moon[0];mx-=w*std::floor(mx/w+0.5f);
        float dm=std::hypot(mx,y+0.5f-moon[1])/moon[2];
        float fill=std::max(1-std::clamp((dp-fillRadius*0.75f)/(fillRadius*0.25f),0.0f,1.0f),1-std::clamp((dm-1.8f)/0.6f,0.0f,1.0f));
        if(fill<=0)continue;
        const SkyRgb &d=s.rgb[y*w+((x+donor)%w+w)%w];SkyRgb &c=rgb[y*w+x];
        c={c.r+(d.r-c.r)*fill,c.g+(d.g-c.g)*fill,c.b+(d.b-c.b)*fill};
    }
    // The stars: specks standing clear of what's round them, each its 3x3 neighbourhood's brightest.
    // Only how many there are and their colour are kept: the shader scatters its own.
    std::vector<SkyRgb> local=boxBlur(rgb,w,h,3);
    std::vector<SkyRgb> nebula=rgb;
    double starSum[3]={};int stars=0;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float l=luma(rgb[y*w+x]),around=luma(local[y*w+x]);
        if(l-around<0.07f||!sky(x,y))continue;
        bool peak=true;
        for(int dy=-1;dy<=1&&peak;++dy)for(int dx=-1;dx<=1;++dx) {
            int yy=y+dy;if((!dx&&!dy)||yy<0||yy>=h)continue;
            if(luma(rgb[yy*w+((x+dx)%w+w)%w])>l){peak=false;break;}
        }
        // Out of the nebula whether a peak or a speck's edge, so its colours hold no stars.
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
            int yy=y+dy;if(yy<0||yy>=h)continue;
            int i=yy*w+((x+dx)%w+w)%w;
            if(luma(rgb[i])-luma(local[i])>0.035f)nebula[i]=local[i];
        }
        if(!peak)continue;
        const SkyRgb &c=rgb[y*w+x];float top=std::max({c.r,c.g,c.b,1.0f});
        starSum[0]+=c.r/top;starSum[1]+=c.g/top;starSum[2]+=c.b/top;++stars;
    }
    nebula=boxBlur(boxBlur(boxBlur(nebula,w,h,2),w,h,2),w,h,2);
    // Its colours from darkest to brightest: 32 steps of the nebula sorted by brightness.
    std::vector<std::pair<float,int>> order;order.reserve(nebula.size());
    double mean=0,spread=0;
    for(size_t i=0;i<nebula.size();++i)if(sky((int)(i%w),(int)(i/w))){order.push_back({luma(nebula[i]),(int)i});mean+=order.back().first;}
    if(order.empty())order.push_back({0.0f,0});
    mean/=order.size();
    for(const auto &o:order)spread+=(o.first-mean)*(o.first-mean);
    spread=std::sqrt(spread/order.size());
    std::sort(order.begin(),order.end());
    texW=crest?w:64;texH=crest?h+2:1;
    std::vector<byte> texels((size_t)texW*texH*4,0);
    for(int k=0;k<32;++k) {
        // Each step the mean of its slice, the ends pulled in past the odd extreme.
        float lo=0.01f+0.985f*k/32.0f,hi=0.01f+0.985f*(k+1)/32.0f;
        size_t a=(size_t)(lo*order.size()),b=std::max(a+1,(size_t)(hi*order.size()));
        double s[3]={};
        for(size_t i=a;i<b&&i<order.size();++i){const SkyRgb &c=nebula[order[i].second];s[0]+=c.r;s[1]+=c.g;s[2]+=c.b;}
        for(int ch=0;ch<3;++ch)texels[4*k+ch]=(byte)std::clamp((int)std::lround(s[ch]/(double)(b-a)),0,255);
        texels[4*k+3]=255;
    }
    // Texel 32: the stars' colour.
    for(int ch=0;ch<3;++ch)texels[4*32+ch]=(byte)std::clamp((int)std::lround(255*(stars?starSum[ch]/stars:1.0)),0,255);
    texels[4*32+3]=255;
    stats[0]=std::clamp(stars/(float)(w*h)*60.0f,0.2f,2.0f);   // how starry, 1 about one star in sixty texels
    stats[1]=(float)std::clamp(spread/std::max(mean,0.02),0.2,1.5);   // how much the nebula varies against its brightness
    stats[2]=(float)mean;
    // The ridge: its crest and painted glow per column, then the painting with the rock marked.
    if(crest) {
        const RidgeGlow &g=ridgeGlow();
        // The crest smoothed along the ridge (B): the glow and the haze hang off it, and off the crest
        // itself they jumped wherever the rock does, in vertical slabs up the sky.
        std::vector<float> soft(crest->begin(),crest->end());
        for(int pass=0;pass<3;++pass) {
            std::vector<float> next(w);
            for(int x=0;x<w;++x){float s=0;for(int d=-10;d<=10;++d)s+=soft[(x+d+w)%w];next[x]=s/21;}
            soft.swap(next);
        }
        for(int x=0;x<w;++x) {
            byte *t=&texels[4*((size_t)w+x)];
            t[0]=(byte)std::clamp((*crest)[x],0,255);
            t[1]=(byte)std::clamp((int)std::lround(255*(x<(int)g.glow.size()?g.glow[x]:0.0f)),0,255);
            t[2]=(byte)std::clamp((int)std::lround(soft[x]),0,255);
            t[3]=255;
        }
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            const SkyRgb &c=s.rgb[(size_t)y*w+x];
            byte *t=&texels[4*((size_t)(y+2)*w+x)];
            t[0]=(byte)std::clamp((int)c.r,0,255);t[1]=(byte)std::clamp((int)c.g,0,255);t[2]=(byte)std::clamp((int)c.b,0,255);
            t[3]=y>=(*crest)[x]?255:0;
        }
    }
    return texels;
}

}
