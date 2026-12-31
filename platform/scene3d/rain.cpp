/* Rain (a WeatherKind; weather.cpp says when it rains and how hard):
   streaks of whole Doom pixels stepping at the tic rate, like the debris,
   falling from the sky ceiling and splashing where they land; on liquids
   they ring. Through a broken window facing the wind it blows in and
   splashes on the sill and floor (wear.cpp soaks them), and while it rains
   the cracked ceilings leak (wear.cpp). On the ground it lies wet in steps
   (rainGround), the glass runs with drops (glass.frag). Render-only, with
   its own random numbers. */
#include "internal.h"
extern "C" {
#include "../audio/sound_options.h"
}

namespace doom3d {
namespace {
// Rain is pale grey-blue catching the sky's tint, unlit; the flashlight
// beam lights it from this too.
std::array<float,3> rainAlbedo() {return {0.5f+0.12f*skyTint[0],0.5f+0.12f*skyTint[1],0.53f+0.12f*skyTint[2]};}
}
namespace {
// The drops being drawn: their colour, and how bright they stay in the dark
// (buildRainDrops).
std::array<float,3> dropAlbedo;
float dropGlow=0;
// At night rain shows only where a light catches it: how far the hour has gone
// dark (as sky_layers.cpp's night), and how much of a drop's own light, the
// level's, goes with it. What the lamps give it stays. Evenly pale over a dark
// yard the drops were a pattern, as the far sheets were (sky.frag).
constexpr float nightDrop=0.55f,nightAlpha=0.3f;   // (at 0.8 and 0.6 there was no rain left but at the lamps)
float rainNight() {return std::clamp((0.9f-levelMood().outdoor)/0.35f,0.0f,1.0f);}
// They glint by the lamps near them (weather_lamps.cpp); unlit, when given,
// takes the colour without that, for the far sheet, and lit how lit by them.
std::array<float,3> rainColor(const sector_t &sector,float x,float y,float z,std::array<float,3> *unlit=nullptr,float *lit=nullptr) {
    std::array<float,3> plain;
    auto color=weatherColor(sector,x,y,z,dropAlbedo,true,LampCatch::Glint,true,&plain,lit);
    // In a sunshower the drops catch the sun: bright against the cloud.
    // (In the flashlight's beam a drop is lit, night or not: it keeps its light and its body there.)
    float night=rainNight(),beam=night>0?std::min(1.0f,beamAt(x,y,z)):0;
    float glow=sunshower()?dropGlow*2.2f:dropGlow,keep=1-nightDrop*night*(1-beam);
    if(lit)*lit=std::max(*lit,beam);
    for(int c=0;c<3;++c) {
        float lamps=std::max(0.0f,color[c]-plain[c]),own=std::max(plain[c],dropAlbedo[c]*glow)*keep;
        color[c]=std::min(1.0f,own+lamps);
        if(unlit)(*unlit)[c]=own;
    }
    return color;
}
const sector_t *sectorAt(float x,float y) {return weatherSectorAt(x,y);}
// A streak of rain whose head is at (x, y, z), moving along (vx, vy, vz):
// length units of it trail behind the head, drawn in pieces of whole Doom
// pixels, so a slant shows as a stair the way an old sprite would draw it.
// Lit by a lamp (lit, 0-1: rainColor) it goes opaque and a third longer by
// how lit it is: a lit streak by a street lamp is solid light.
void streak(const Uniforms &camera,float x,float y,float z,float vx,float vy,float vz,float length,int pieces,
            const std::array<float,3> &color,float alpha,float lit=0) {
    float speed=std::sqrt(vx*vx+vy*vy+vz*vz);
    if(speed<1) return;
    alpha+=(1-alpha)*lit;length*=1+0.35f*lit;
    float step=length/pieces,dx=vx/speed,dy=vy/speed,dz=vz/speed;
    for(int k=0;k<pieces;++k) {
        float back=step*(k+0.5f);
        pixelBlock(particleVertices,camera,x-dx*back,y-dy*back,z-dz*back,0.55f,step/0.55f,color,false,&dropAlbedo,true,nullptr,alpha,1,1,MODE_PARTICLE_DAYLIT);
    }
}
// A drop landing at (x, y, z): on a floor two specks jump aside over three
// tics; on a liquid (or a puddle) a ring of pixels grows round it.
void splash(const Uniforms &camera,float x,float y,float z,float tics,const sector_t &sector,uint32_t seed,bool puddle=false) {
    size_t index=&sector-sectors;
    bool liquid=puddle||(index<sectorMist.size()&&sectorMist[index].liquid);
    auto color=rainColor(sector,x,y,z);
    int tic=(int)tics;
    if(liquid) {
        if(tic>3) return;
        float radius=1.5f+1.5f*tic;
        int count=4+2*tic;
        for(int n=0;n<count;++n) {
            float a=(n+hashUnit(n,tic,seed)*0.5f)*2*(float)doomPi/count;
            pixelBlock(particleVertices,camera,x+std::cos(a)*radius,y+std::sin(a)*radius,z+0.3f,0.5f,1,color,true,nullptr,true,nullptr,0.55f-0.1f*tic,1,1,MODE_PARTICLE_DAYLIT);
        }
        return;
    }
    if(tic>2) return;
    float angle=hashUnit(5,6,seed)*2*(float)doomPi,out=1.0f+1.2f*tic,up=tic==1?1.5f:0.5f;
    for(int side=-1;side<=1;side+=2)
        pixelBlock(particleVertices,camera,x+std::cos(angle)*out*side,y+std::sin(angle)*out*side,z+up,0.5f,1,color,true,nullptr,true,nullptr,0.6f,1,1,MODE_PARTICLE_DAYLIT);
}
// The drops round the eye as worked out for this tic (buildRainDrops): the
// clock is the tic's, so where each drop is, and whether it falls or
// splashes, holds for every frame of the tic. Only what hangs on the view
// (how far, behind the eye, how faint, the colour in the beam) is left to
// each frame. Worked out again on a new tic, when the eye has gone more than
// home units from where they were worked out from, or when anything they
// hang on changes: the wind, how hard it falls, the shoves, the settings,
// the level, and the heights as drawn while a sector moves (they blend
// between tics then).
struct Drop {
    int gx,gy;float x0,y0;   // its cell and its place in it, for the view's tests
    const sector_t *sector;
    bool falling;            // a streak at x, y, z, else a splash at x, y on floor
    float x,y,z,speed,alpha,floor,tics;
    uint32_t own;
};
struct DropKey {
    unsigned level,settings,shoves;int tic;uint32_t seed;
    float now,fall,windX,windY,blend;
    bool operator==(const DropKey &o) const {
        return level==o.level&&settings==o.settings&&shoves==o.shoves&&tic==o.tic&&seed==o.seed&&now==o.now&&fall==o.fall&&
               windX==o.windX&&windY==o.windY&&blend==o.blend;
    }
};
std::vector<Drop> drops;
DropKey dropsKey{};
bool dropsMade=false;
float dropsHome[2];
constexpr float dropCell=16,dropReach=640,dropHome=64;
// Whether any sector's height as drawn blends between tics this frame (sectorHeight).
bool heightsBlend() {
    size_t count=std::min(oldHeights.size(),(size_t)numsectors);
    for(size_t i=0;i<count;++i)
        if(oldHeights[i][0]!=units(sectors[i].floorheight)||oldHeights[i][1]!=units(sectors[i].ceilingheight))return true;
    return false;
}
void makeDrops(float ex,float ey,uint32_t levelSeed,float now) {
    drops.clear();
    float density=0.7f*fallNow;
    int gx0=(int)std::floor((ex-dropReach-dropHome)/dropCell),gx1=(int)std::floor((ex+dropReach+dropHome)/dropCell);
    int gy0=(int)std::floor((ey-dropReach-dropHome)/dropCell),gy1=(int)std::floor((ey+dropReach+dropHome)/dropCell);
    for(int gy=gy0;gy<=gy1;++gy)for(int gx=gx0;gx<=gx1;++gx) {
        if(hashUnit(gx,gy,levelSeed)>=density) continue;
        float x0=(gx+hashUnit(gx,gy,levelSeed^1u))*dropCell,y0=(gy+hashUnit(gx,gy,levelSeed^2u))*dropCell;
        const sector_t *sector=sectorAt(x0,y0);
        if(!sector||!underSky(int(sector-sectors))) continue;
        float floor=floorZ(sector),top=skyFallTop(*sector,208),height=top-floor;
        if(height<8) continue;
        uint32_t seed=hash32((uint32_t)gx*73856093u^(uint32_t)gy*19349663u^levelSeed);
        float speed=520*(0.85f+0.3f*hashUnit(gx,gy,levelSeed^3u)),fall=height/speed,period=fall+0.15f;
        float clock=now+hashUnit(gx,gy,levelSeed^4u)*period*7;
        int cycle=(int)std::floor(clock/period);
        float age=clock-cycle*period;
        uint32_t own=seed^(uint32_t)cycle*2654435761u;
        // It lands in its cell, coming in on the wind from upwind of it; on
        // the way it may cross other open sky, or pass over a roof, never
        // through a room.
        float lx=x0+(hashUnit(cycle,1,own)-0.5f)*dropCell*0.5f,ly=y0+(hashUnit(cycle,2,own)-0.5f)*dropCell*0.5f;
        float early=std::min(age,fall)-fall;
        float x=lx+windNow[0]*early,y=ly+windNow[1]*early;
        const sector_t *landing=sectorAt(lx,ly);
        if(landing!=sector) continue;
        float zHere=top-speed*std::min(age,fall);
        if(!fliesOutside(*sector,x,y,zHere)) continue;
        // The air's push (air_push.cpp): the gusts, landing still in its cell, and any blast's shove.
        if(age<fall) {
            float push[3];
            airShift(int(sector-sectors),x,y,zHere,now,now-early,push);
            airKeep(x,y,push,[&](float px,float py){return fliesOutside(*sector,px,py,zHere+push[2]);});
            x+=push[0];y+=push[1];zHere+=push[2];
        }
        if(age<fall) {
            float z=zHere;
            if(z<floor+1) continue;
            drops.push_back({gx,gy,x0,y0,sector,true,x,y,z,speed,0.32f+0.25f*hashUnit(cycle,3,own),floor,0,own});
        }
        else drops.push_back({gx,gy,x0,y0,sector,false,lx,ly,0,speed,0,floor,(age-fall)*TICRATE,own});
    }
}
}

// The rain around the eye: one drop per 16-unit cell in a share of the
// cells as heavy as the rain (the same cells first as it thickens, so it
// grows rather than shuffles), out to 640 units, in sky sectors only, each
// falling from the sky down its sector's height and splashing. A streak is
// as long as the drop falls in a tic, so each tic's takes up where the last
// left off and the fall reads unbroken rather than jumping, and it fades
// with distance into the far sheet sky.frag draws past the map's sky, which
// takes on the colour of the farthest drops. Then the broken windows the
// wind blows it in by.
void buildRainDrops(const Uniforms &camera,const std::array<float,3> &albedo,float glow) {
    dropAlbedo=albedo;dropGlow=glow;
    const uint32_t levelSeed=weatherSeed();
    constexpr float reach=dropReach;
    float now=std::floor(gameSeconds()*TICRATE)/TICRATE;
    DropKey key={r_levelserial,settingsSerial,disturbanceSerial(),leveltime,levelSeed,now,fallNow,windNow[0],windNow[1],
                 heightsBlend()?renderFraction:-1.0f};
    if(!dropsMade||!(key==dropsKey)||std::abs(camera.eye[0]-dropsHome[0])>dropHome||std::abs(camera.eye[1]-dropsHome[1])>dropHome) {
        makeDrops(camera.eye[0],camera.eye[1],levelSeed,now);
        dropsMade=true;dropsKey=key;dropsHome[0]=camera.eye[0];dropsHome[1]=camera.eye[1];
    }
    int gx0=(int)std::floor((camera.eye[0]-reach)/dropCell),gx1=(int)std::floor((camera.eye[0]+reach)/dropCell);
    int gy0=(int)std::floor((camera.eye[1]-reach)/dropCell),gy1=(int)std::floor((camera.eye[1]+reach)/dropCell);
    float flat=std::hypot(camera.forward[0],camera.forward[1]);
    float fx=flat>1e-3f?camera.forward[0]/flat:0,fy=flat>1e-3f?camera.forward[1]/flat:0;
    for(const Drop &d:drops) {
        if(d.gx<gx0||d.gx>gx1||d.gy<gy0||d.gy>gy1) continue;
        float dx=d.x0-camera.eye[0],dy=d.y0-camera.eye[1],distance=std::hypot(dx,dy);
        // Behind the eye only near it, where a glance down still shows them.
        if(distance>reach||(distance>96&&(dx*fx+dy*fy)<-0.3f*distance&&flat>0.5f)) continue;
        if(d.falling) {
            float alpha=d.alpha*(1-0.45f*distance/reach);
            std::array<float,3> unlit;
            float lit=0;
            auto color=rainColor(*d.sector,d.x,d.y,d.z,&unlit,&lit);
            if(distance>reach*0.5f) farFall.see(unlit);
            // (Thinner in the dark where no lamp lights it: a dark streak over a lit wall is no rain.)
            streak(camera,d.x,d.y,d.z,windNow[0],windNow[1],-d.speed,d.speed/TICRATE,distance<320?3:distance<520?2:1,color,alpha*std::min(1.0f,fallNow*2)*(1-nightAlpha*rainNight()),lit);
        }
        else if(distance<384) splash(camera,d.x,d.y,d.floor,d.tics,*d.sector,d.own);
    }
    // Until any show on a level, the far sheet takes rain at the outdoors'
    // usual light.
    float light=std::clamp(0.6f*levelMood().outdoor,0.12f,1.0f);
    std::array<float,3> usual;
    for(int c=0;c<3;++c)usual[c]=std::max(dropAlbedo[c]*light*1.15f+0.04f,dropAlbedo[c]*dropGlow);
    farFall.settle(usual);
    // Through broken windows: drops blown in across the opening, slow at
    // first and falling ever faster, to splash on the sill or the floor
    // inside. As many as the window is wide, the rain heavy and the wind
    // blowing in; none through a window the rain slants away from.
    for(int i=0;i<windowPaneCount();++i) {
        PaneView p;
        if(!windowPane(i,p)||!letsWeatherIn(p)||p.top-p.bottom<4) continue;
        float ex=p.bx-p.ax,ey=p.by-p.ay,len=std::hypot(ex,ey);
        float mx=(p.ax+p.bx)/2,my=(p.ay+p.by)/2;
        if(len<4||std::hypot(mx-camera.eye[0],my-camera.eye[1])>reach) continue;
        float in=paneInward(p);
        // A draft through the room carries more in; with nowhere to go only a few.
        int count=std::min(32,(int)std::lround(len/5*fallNow*in*(0.3f+0.7f*paneDraft(p))));
        // Through as the drops outside fall: on the whole wind its way (at
        // least a little inward) and as fast, so none changes pace at the glass.
        float vx=windNow[0],vy=windNow[1],into=vx*p.inX+vy*p.inY;
        if(into<30) {vx+=p.inX*(30-into);vy+=p.inY*(30-into);}
        for(int n=0;n<count;++n) {
            uint32_t seed=p.seed^(uint32_t)n*0x9e3779b9u;
            float period=0.55f+0.3f*hashUnit(n,0,seed),clock=now+hashUnit(n,1,seed)*period*5;
            int cycle=(int)std::floor(clock/period);
            float age=clock-cycle*period;
            uint32_t own=seed^(uint32_t)cycle*2654435761u;
            float u=hashUnit(cycle,1,own)*len,z0=p.bottom+(p.top-p.bottom)*(0.2f+0.8f*hashUnit(cycle,2,own));
            float fall=520*(0.85f+0.3f*hashUnit(cycle,3,own));
            float x=p.ax+ex/len*u+vx*age,y=p.ay+ey/len*u+vy*age,z=z0-fall*age;
            paneShove(p,x,y,z,now);   // a blast's shove (air_push.cpp)
            const sector_t *at=sectorAt(x,y);
            if(!at||(at!=&sectors[p.frame]&&at!=&sectors[p.inner>=0?p.inner:p.frame]&&at!=&sectors[p.outer])) continue;
            float floor=floorZ(at);
            if(z>floor+1) {
                float lit=0;
                auto color=rainColor(*at,x,y,z,nullptr,&lit);
                streak(camera,x,y,z,vx,vy,-fall,fall/TICRATE,2,color,0.45f,lit);
                continue;
            }
            // Landed: when it reached the floor, then the splash from there.
            float landed=std::max(0.0f,z0-floor)/fall;
            float lx=p.ax+ex/len*u+vx*landed,ly=p.ay+ey/len*u+vy*landed;
            const sector_t *under=sectorAt(lx,ly);
            if(under)splash(camera,lx,ly,floorZ(under),(age-landed)*TICRATE,*under,own);
        }
    }
    // Leaks (wear.cpp): a drop swells at the crack, lets go, falls and
    // rings the puddle below, one about every second.
    for(const CeilingLeak &l:ceilingLeaks()) {
        if(std::hypot(l.x-camera.eye[0],l.y-camera.eye[1])>reach)continue;
        const sector_t &sector=sectors[l.sector];
        float top=ceilZ(&sector),floor=floorZ(&sector),fall=std::sqrt(2*std::max(0.0f,top-floor)/800);
        float period=0.8f+0.5f*hashUnit(3,0,l.seed)+fall,clock=now+hashUnit(4,0,l.seed)*period,age=clock-std::floor(clock/period)*period;
        float hang=period-fall-0.15f;
        auto color=rainColor(sector,l.x,l.y,top);
        if(age<hang) {
            if(age>hang*0.4f)pixelBlock(particleVertices,camera,l.x,l.y,top-0.6f,0.5f,1,color,false,nullptr,true,nullptr,0.6f,1,1,MODE_PARTICLE_DAYLIT);
        }
        else if(age<hang+fall) {
            float t=age-hang,z=top-400*t*t;
            streak(camera,l.x,l.y,z,0,0,-800*t-1,3,1,rainColor(sector,l.x,l.y,z),0.6f);
        }
        else splash(camera,l.x,l.y,floor,(age-hang-fall)*TICRATE,sector,l.seed,true);
    }
}

// Under the sea (Game_UnderSea, Heretic's E3): now and then a drop of condensation lets go of the
// dome's glass far overhead and comes down on the open ground, as a leak's does, already falling
// fast when it comes out of the sky; it splashes, rings a pool, and near the eye it is heard (the
// walls' drip, I_CondensationDrip). One chance per 192-unit cell out to 768 units, each cell on
// its own slow clock (a drop every 12 to 30 seconds, somewhere in it), so about one a second
// lands somewhere round the eye. Its own random numbers, a tic at a time.
void buildCondensation(const Uniforms &camera) {
    constexpr float cell=192,reach=768,startSpeed=480,gravity=800;
    dropAlbedo=rainAlbedo();dropGlow=0;
    const uint32_t levelSeed=weatherSeed()^0x5eadu;
    float now=std::floor(gameSeconds()*TICRATE)/TICRATE;
    static std::unordered_map<uint64_t,int> heard;   // each cell's last drop heard
    static unsigned heardLevel=~0u;
    if(heardLevel!=r_levelserial) {heard.clear();heardLevel=r_levelserial;}
    int gx0=(int)std::floor((camera.eye[0]-reach)/cell),gx1=(int)std::floor((camera.eye[0]+reach)/cell);
    int gy0=(int)std::floor((camera.eye[1]-reach)/cell),gy1=(int)std::floor((camera.eye[1]+reach)/cell);
    for(int gy=gy0;gy<=gy1;++gy)for(int gx=gx0;gx<=gx1;++gx) {
        float period=12+18*hashUnit(gx,gy,levelSeed),clock=now+hashUnit(gx,gy,levelSeed^1u)*period;
        int cycle=(int)std::floor(clock/period);
        float age=clock-cycle*period;
        uint32_t own=hash32((uint32_t)gx*73856093u^(uint32_t)gy*19349663u^levelSeed^(uint32_t)cycle*2654435761u);
        float x=(gx+hashUnit(cycle,1,own))*cell,y=(gy+hashUnit(cycle,2,own))*cell;
        if(std::hypot(x-camera.eye[0],y-camera.eye[1])>reach)continue;
        const sector_t *sector=sectorAt(x,y);
        if(!sector||!underSky(int(sector-sectors)))continue;
        float floor=floorZ(sector),top=skyFallTop(*sector,208),height=top-floor;
        if(height<8)continue;
        // Down from the sky ceiling: height = v t + g t^2 / 2.
        float fall=(-startSpeed+std::sqrt(startSpeed*startSpeed+2*gravity*height))/gravity;
        if(age<fall) {
            float z=top-startSpeed*age-0.5f*gravity*age*age;
            streak(camera,x,y,z,0,0,-(startSpeed+gravity*age),5,1,rainColor(*sector,x,y,z),0.55f);
            continue;
        }
        float tics=(age-fall)*TICRATE;
        if(tics>4)continue;
        splash(camera,x,y,floor,tics,*sector,own);
        // Heard once, near enough.
        uint64_t key=((uint64_t)(uint32_t)gx<<32)|(uint32_t)gy;
        float distance=std::hypot(x-camera.eye[0],y-camera.eye[1]);
        auto at=heard.find(key);
        if(distance<512&&(at==heard.end()||at->second!=cycle)) {
            heard[key]=cycle;
            I_CondensationDrip(x,y,floor+1,0.5f*(1-distance/512));
        }
    }
}

// How wet the ground lies under the rain: the foot of a wall facing it runs
// soaked, the lee of a wall, roof or ledge stays nearly dry; elsewhere in
// patches damp, wet and soaked with puddles between.
float rainGround(const WeatherGround &cell) {
    float n=valueNoise(cell.x,cell.y,72,cell.seed),wet=n<0.4f?0.35f:n<0.68f?0.6f:0.85f;
    if(valueNoise(cell.x,cell.y,40,cell.seed^0x165667b1u)>0.7f)wet=1;
    if(cell.windward)wet=std::max(wet,0.9f);
    if(cell.lee)wet=0.12f;
    return wet;
}
static void buildRain(const Uniforms &camera) {buildRainDrops(camera,rainAlbedo(),0);}
// What rain blows in by a door opened during play runs out over the floor
// as a wet film: it spreads, runs down steps, drains past two units and
// dries in four minutes; a unit and a half deep is soaked.
const FilmRules rainFilm={1.0f,4,0.2f,0,2,240,1,1.5f,true};
// Rain falls about four and a half units for one across, wets the glass in
// about 6 seconds and soaks the floor under a broken window in about 8; by
// a door it soaks in fast and close to it.
const WeatherKind rainWeather={"rain",4.5f,6,8,false,rainGround,buildRain,I_AmbienceRain,nullptr,6,false,nullptr,nullptr,true,true,
                               &rainFilm,false,2.5f,0,INFINITY,0.2f,32};
} // namespace doom3d
