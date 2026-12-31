/* Waterfalls' feet (settings.waterfallFoam): where a wall painted as falling
   water (Game_WallSurface GAME_SURFACE_LIQUID: Heretic's WATRWAL) comes down
   on a floor, the water churns up foam and throws spray. A drawn effect, not a
   simulation, like the spouts (liquids.cpp): texels of foam on the water and
   Doom-pixel drops, rebuilt each frame from each foot's own seed and the clock,
   stepped every few tics. The feet are found once a level; only those near the
   eye and in view draw. The foam on the wall itself is world.frag's. */
#include "internal.h"
extern "C" {
void R_TextureName(int texture,char *name);
}

namespace doom3d {
namespace {
// A foot: the bottom edge of a falling-water section, (ax,ay) to (bx,by), out into
// its own sector along (nx,ny). back: the sector the water falls from (its floor
// the top of a lower section), -1 for a one-sided wall falling from the ceiling.
// water: what the fall brings for each 64 units of its foot against the level's typical fall
// (water_flow.cpp), 1 where unknown.
struct Foot { float ax,ay,bx,by,nx,ny,length; int sector,back,texture; uint32_t seed; float water=1; };
std::vector<Foot> feet;
unsigned feetSerial=~0u;
int feetLips=-1;   // the lip radius the feet were laid for (a lip's curtain lands out from its riser)
// Foam churns in steps of three tics; spray moves in steps of two, as the plunges' globs do.
constexpr float foamTics=3,sprayTics=2;

bool fallingWater(int texture) {
    if(texture<=0)return false;
    char name[9]={};R_TextureName(texture,name);
    return Game_WallSurface(name)==GAME_SURFACE_LIQUID;
}
}
// The step down from higher water (its lower section, its foot on this side's floor), or
// a one-sided wall of falling water: its texture, else 0.
int fallTexture(const line_t &line,int side) {
    if(line.sidenum[side]<0)return 0;
    const side_t &s=sides[line.sidenum[side]];
    const sector_t *back=side?line.frontsector:line.backsector;
    if(s.sector==back)return 0;
    return back?(fallingWater(s.bottomtexture)?s.bottomtexture:0):(fallingWater(s.midtexture)?s.midtexture:0);
}
namespace {
void findFeet() {
    feet.clear();feetSerial=r_levelserial;feetLips=settings.waterfallLips;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        float ax=units(line.v1->x),ay=units(line.v1->y),bx=units(line.v2->x),by=units(line.v2->y);
        float ex=bx-ax,ey=by-ay,length=std::hypot(ex,ey);
        if(length<4)continue;
        for(int side=0;side<2;++side) {
            int texture=fallTexture(line,side);
            if(!texture)continue;
            const side_t &s=sides[line.sidenum[side]];
            const sector_t *back=side?line.frontsector:line.backsector;
            // Doom's front side is on the line's right.
            float sign=side?-1.0f:1.0f,nx=ey/length*sign,ny=-ex/length*sign;
            // Under a lip (water_lips.cpp) the curtain lands that far out from the riser.
            float out=waterLipReach(i,side);
            feet.push_back({ax+nx*out,ay+ny*out,bx+nx*out,by+ny*out,nx,ny,length,int(s.sector-sectors),back?int(back-sectors):-1,texture,
                            hash32((uint32_t)i*2654435761u^(uint32_t)side*0x9e3779b9u)});
            if(float water=waterLandingWater(i,side);water>0)feet.back().water=water;
        }
    }
}
// Smooth noise along a line: a ragged edge that wanders, not one that jitters.
float wander(float x,uint32_t seed) {
    int i=(int)std::floor(x);float f=x-i;f=f*f*(3-2*f);
    float a=hashUnit(i,0,seed),b=hashUnit(i+1,0,seed);
    return a+(b-a)*f;
}
}

// Along each foot foam lies on the water, the water itself made brighter in whole
// texels on the flat's own grid (flowing water scrolls by whole texels on it too),
// as the splash rings' crests brighten it (crestOf): densest at the fall,
// pushed out from it and thinning to a ragged edge that wanders along the foot
// and breathes, wider under taller falls, churning every three tics. Far off its
// texels grow to a Doom pixel, on the same grid, so nothing crawls as the view
// turns. Laid as runs along each row of texels, a quad a run. The wall's own
// foam is painted by world.frag. Spray falls: drops flung off the lower curtain
// out over the water, coming down a few units out; where the water hits, it
// hops a little. A foot on dry ground throws only a little spray; frozen water
// (Phobos, water_ice.cpp) none.
void buildWaterfallFoam(const Uniforms &camera) {
    if(!settings.waterfallFoam||camera.effects[2]!=0)return;
    if(feetSerial!=r_levelserial||feetLips!=settings.waterfallLips)findFeet();
    if(feet.empty())return;
    float now=gameSeconds();
    float churn=std::floor(now*TICRATE/foamTics)*foamTics/TICRATE,flight=std::floor(now*TICRATE/sprayTics)*sprayTics/TICRATE;
    float perPixel=1/(100*camera.projection[1]);   // map units per Doom pixel at depth 1
    for(const Foot &f:feet) {
        const sector_t &sector=sectors[f.sector];
        float floor=floorZ(&sector),room=ceilZ(&sector)-floor;
        float fall=f.back>=0?floorZ(&sectors[f.back])-floor:room;
        if(fall<4||room<8)continue;
        float tx=(f.bx-f.ax)/f.length,ty=(f.by-f.ay)/f.length;
        float t=std::clamp((camera.eye[0]-f.ax)*tx+(camera.eye[1]-f.ay)*ty,0.0f,f.length);
        float nearX=f.ax+tx*t,nearY=f.ay+ty*t;
        float away=std::hypot(nearX-camera.eye[0],nearY-camera.eye[1]);
        if(away>1536)continue;
        float lo=-8,hi=f.length+8;
        if(!clipToView(camera,f.ax,f.ay,floor,tx,ty,-48,48,lo,hi))continue;
        lo=std::max(lo,0.0f);hi=std::min(hi,f.length);
        if(lo>hi)continue;
        bool liquid=sectorMist[f.sector].liquid&&poolIce(f.sector).ice<=0;
        if(liquid&&waterIceAt(nearX+f.nx*8,nearY+f.ny*8)>=0.35f)continue;   // the foot frozen in (water_ice.cpp)
        float z=floor+decalLift(nearX,nearY,camera)+0.1f;
        // Drops are the water too: crests that brighten what they fly over (the falling water
        // behind, the pool below) in its own hue and light. Painted foam colors came out grey:
        // dim blue falls on the palette's greys, and lit by the room it was darker than the
        // water round it.
        auto put=[&](float x,float y,float zz,float size,float fresh) {
            pixelBlock(crestVertices,camera,x,y,zz,size,1,crestOf(f.sector,fresh),true,nullptr,false,&crestCells);
        };
        // The fall's height sets how hard its foot churns: 1 for 128 units (a storey), from a
        // 16-unit step between strips of a river (a faint burble) to the 500-unit falls (3).
        // Taller: a wider, thicker band, more drops thrown further.
        // And the water it brings: a fall fed by the whole river above churns harder than a
        // trickle off a headwater of the same height.
        float scale=std::clamp(fall/128*std::clamp(std::sqrt(f.water),0.6f,2.0f),0.15f,3.0f);
        float width=0.4f+0.6f*std::pow(scale,0.75f);            // the band's reach, the spray's
        float thick=0.45f+0.55f*std::min(scale,1.0f);           // how much of the band is foam
        uint32_t seed=f.seed;
        if(liquid) {
            const float drift=9;   // units a second the foam is pushed out from the fall
            // Texel size here: 1 near, doubling where a Doom pixel at the foot's nearest is wider.
            float px=f.ax+tx*std::clamp(t,lo,hi),py=f.ay+ty*std::clamp(t,lo,hi);
            float depth=std::max(4.0f,(px-camera.eye[0])*camera.forward[0]+(py-camera.eye[1])*camera.forward[1]+(z-camera.eye[2])*camera.forward[2]);
            int level=0;
            while(level<3&&float(1<<level)<depth*perPixel)++level;
            float cell=float(1<<level),most=19*width;
            // The band's box: the stretch of the foot that shows, pushed out by its widest reach.
            float xs[4]={f.ax+tx*lo,f.ax+tx*hi,f.ax+tx*lo+f.nx*most,f.ax+tx*hi+f.nx*most};
            float ys[4]={f.ay+ty*lo,f.ay+ty*hi,f.ay+ty*lo+f.ny*most,f.ay+ty*hi+f.ny*most};
            int x0=(int)std::floor(*std::min_element(xs,xs+4)/cell),x1=(int)std::floor(*std::max_element(xs,xs+4)/cell);
            int y0=(int)std::floor(*std::min_element(ys,ys+4)/cell),y1=(int)std::floor(*std::max_element(ys,ys+4)/cell);
            // The foam is the water churned up, not paint over it: crests (crestVertices) that
            // brighten the water as drawn, its own hue, light and reflection kept. Three steps:
            // old foam, foam, and fresh foam close to the fall.
            std::array<float,3> shades[3];
            for(int k=0;k<3;++k)shades[k]=crestOf(f.sector,0.5f+0.25f*k);
            auto run=[&](int from,int to,int row,int shade) {
                if(shade<0||to<=from)return;
                float left=from*cell,right=to*cell,bottom=row*cell,top=bottom+cell;
                auto corner=[&](float x,float y){Vertex v={x,y,z,0,0,1,0u};v.red=shades[shade][0];v.green=shades[shade][1];v.blue=shades[shade][2];return v;};
                quad(crestVertices,corner(left,top),corner(right,top),corner(right,bottom),corner(left,bottom));
            };
            for(int iy=y0;iy<=y1;++iy) {
                int start=x0,current=-1;
                for(int ix=x0;ix<=x1+1;++ix) {
                    int shade=-1;
                    if(ix<=x1) {
                        float rx=(ix+0.5f)*cell-f.ax,ry=(iy+0.5f)*cell-f.ay;
                        float a=rx*tx+ry*ty,out=rx*f.nx+ry*f.ny;
                        if(out>0&&a>=lo&&a<=hi) {
                            // Ragged: the band's reach wanders along the foot and breathes with the churn.
                            float reach=(5+10*wander(a/22,seed)+4*wander(a/9+churn*0.6f,seed^0x5f1u))*width;
                            if(out<reach) {
                                float share=out/reach;
                                int along=(int)std::floor(a/cell),k=(int)std::floor((out-drift*churn)/cell);
                                if(hashUnit(along,k,seed^(uint32_t)level*0x2c1b3c6du)<(0.95f-0.8f*share)*thick)
                                    shade=share<0.3f?2:hashUnit(along,k,seed^0x7a5u)<0.5f?1:0;
                            }
                        }
                    }
                    if(shade!=current) {run(start,ix,iy,current);start=ix;current=shade;}
                }
            }
        }
        // Spray off the curtain: from every slot along the foot a few drops leave the
        // falling water low down, flung out with a little lift or none, and fall back in a
        // few units out; each on a cycle of its own, thrown differently each time.
        if(away>1024)continue;
        const float gravity=420;
        float reachOut=liquid?width:width*0.55f,curtain=std::min(fall,40.0f);
        int slots=liquid?std::clamp((int)std::lround(1+1.5f*scale),1,5):1;
        for(int i=(int)std::floor(lo/8);i<=(int)std::ceil(hi/8);++i) {
            for(int d=0;d<slots;++d) {
                uint32_t drop=seed^(uint32_t)(i*977+d*131);
                float a=i*8.0f+(hashUnit(i,d,seed^0x3b1u)-0.5f)*7;
                if(a<0||a>f.length)continue;
                float rest=0.1f+0.4f*hashUnit(i,d,seed^0x51u);
                float clock=flight+hashUnit(i,d,seed^0x77u)*4;
                // The cycle's length from a typical throw; each throw then lands within it.
                float period=std::sqrt(2*curtain*0.6f/gravity)+rest;
                int cycle=(int)std::floor(clock/period);
                float s=clock-cycle*period;
                float start=2+curtain*0.8f*hashUnit(cycle,d,drop^0x11u),lift=(hashUnit(cycle,d,drop^0x22u)-0.6f)*40;
                float out=(18+30*hashUnit(cycle,d,drop^0x33u))*reachOut,lean=(hashUnit(cycle,d,drop^0x44u)-0.5f)*10;
                float height=start+lift*s-0.5f*gravity*s*s;
                if(height<0)continue;
                height=std::min(height,room-3);
                float x=f.ax+tx*(a+lean*s)+f.nx*(0.5f+out*s),y=f.ay+ty*(a+lean*s)+f.ny*(0.5f+out*s);
                float size=hashUnit(cycle,d,drop^0x55u)<0.3f?2.0f:1.0f;
                put(x,y,floor+height,size,hashUnit(cycle,d,drop^0x66u)<0.5f?0.75f:1.0f);
            }
        }
        // Where the water hits: little hops off the surface, a unit or two high, falling straight back.
        if(!liquid)continue;
        for(int i=(int)std::floor(lo/5);i<=(int)std::ceil(hi/5);++i) {
            float a=i*5.0f+(hashUnit(i,0,seed^0x81u)-0.5f)*4;
            if(a<0||a>f.length)continue;
            float up=(22+22*hashUnit(i,1,seed^0x82u))*std::sqrt(std::min(scale,2.0f)),air=2*up/gravity,period=air+0.15f+0.4f*hashUnit(i,2,seed^0x83u);
            float clock=flight+hashUnit(i,3,seed^0x84u)*4;
            int cycle=(int)std::floor(clock/period);
            float s=clock-cycle*period;
            if(s>air)continue;
            float height=up*s-0.5f*gravity*s*s,out=1+5*hashUnit(cycle,i,seed^0x85u);
            put(f.ax+tx*a+f.nx*out,f.ay+ty*a+f.ny*out,floor+height,1,0.75f);
        }
    }
}
}
