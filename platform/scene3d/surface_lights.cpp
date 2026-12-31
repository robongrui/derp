/* Light from glowing wall and floor textures, grouped into tiles that
   see each other. */
#include "internal.h"
extern "C" {
}

namespace doom3d {
std::vector<SurfaceLight> surfaceLights;
static std::map<SurfaceLightKey,int> surfaceGroups; // Tile key to visibility group (groupSurfaceLights).
// Changes whenever a cell is grouped anew (keptMergedLights merges again then).
static unsigned groupSerial=0;
unsigned surfaceGroupSerial() {return groupSerial;}
float surfaceEye[3];
SurfaceLightSelection surfaceSelection;
uint64_t surfaceLightTime;
// A flat lamp's light in one repeat of its picture: where the glow it shows there is, which repeat
// (u, v: floor(x/width), floor(-y/height), as shot_lights.cpp counts them) and the share of that
// repeat's glow inside the sector.
struct FlatLightSample { Point point; int u,v; float share; };
static std::map<std::tuple<int,int,const Image*>,std::vector<FlatLightSample>> flatLightSamples;
// A wall light's normal from its merge group (facing 2+ the normal's
// octant), for doom_panel_emission; flat lights have none.
std::array<float,2> panelNormal(const SurfaceLight &light) {
    if(light.facing<2)return {0,0};
    float angle=(light.facing-2)*(float)(M_PI/4);
    return {std::cos(angle),std::sin(angle)};
}
// Visibility groups of emissive tiles (SurfaceLight::group), per level: in
// each merge cell, a tile joins the first group whose first tile it sees
// along a bake ray, else starts its own. Cells are regrouped whenever a tile
// first appears (a moving door reshapes its wall pieces); the bake map's
// heights at that moment decide.
static bool tileSees(const SurfaceLight &a,const SurfaceLight &b) {
    float d[3]={b.x-a.x,b.y-a.y,b.z-a.z},length=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
    if(length<1)return true;
    for(float &c:d)c/=length;
    int sector=(int)(R_PointInSubsector((fixed_t)(a.x*FRACUNIT),(fixed_t)(a.y*FRACUNIT))->sector-sectors);
    return traceRay(bakeMap,sector,a.x,a.y,a.z,d,length-0.5f,SkyCeiling::open);
}
static void groupSurfaceLights(std::vector<SurfaceLight> &tiles) {
    if(bakeMap.sectors.size()!=(size_t)numsectors)return;
    std::set<SurfaceLightKey> stale;
    for(auto &tile:tiles) {
        auto known=surfaceGroups.find(tile.key);
        if(known!=surfaceGroups.end())tile.group=known->second;
        else {tile.group=0;stale.insert(surfaceCell(tile));}
    }
    if(stale.empty())return;
    ++groupSerial;
    std::map<SurfaceLightKey,std::vector<SurfaceLight*>> cells;
    for(auto &tile:tiles) {
        SurfaceLight plain=tile;plain.group=0;
        SurfaceLightKey cell=surfaceCell(plain);
        if(stale.count(cell))cells[cell].push_back(&tile);
    }
    for(auto &entry:cells) {
        auto &members=entry.second;
        std::sort(members.begin(),members.end(),[](const SurfaceLight *a,const SurfaceLight *b){return a->key<b->key;});
        std::vector<const SurfaceLight*> seeds;
        std::vector<std::array<float,4>> sums; // Each group's weighted position sum and weight.
        auto centerOf=[](const SurfaceLight &like,const std::array<float,4> &sum) {
            SurfaceLight center=like;center.x=sum[0]/sum[3];center.y=sum[1]/sum[3];center.z=sum[2]/sum[3];
            return center;
        };
        // A tile joins the first group whose first tile it sees; strict, it
        // also needs the group's center with it added in view of both.
        auto seed=[&](const std::vector<SurfaceLight*> &tiles,size_t first,bool strict) {
            for(SurfaceLight *tile:tiles) {
                float w=std::max(tile->strength,0.001f);
                std::array<float,4> own={tile->x*w,tile->y*w,tile->z*w,w};
                int group=-1;
                for(size_t n=first;n<seeds.size()&&group<0;++n) {
                    if(!tileSees(*tile,*seeds[n]))continue;
                    if(strict) {
                        std::array<float,4> with=sums[n];for(int c=0;c<4;++c)with[c]+=own[c];
                        SurfaceLight center=centerOf(*tile,with);
                        if(!tileSees(*tile,center)||!tileSees(*seeds[n],center))continue;
                    }
                    group=(int)n;
                }
                if(group<0) {group=(int)seeds.size();seeds.push_back(tile);sums.push_back({});}
                for(int c=0;c<4;++c)sums[group][c]+=own[c];
                tile->group=group;
            }
        };
        seed(members,0,false);
        // The merged light stands at its group's weighted center (as in
        // mergeSurfaceLights); tiles that cannot see it, around a corner of
        // an odd-shaped room or pool, regroup strictly among themselves, and
        // any still cut off stand alone.
        for(int pass=0;pass<6;++pass) {
            std::vector<SurfaceLight*> cut;
            for(SurfaceLight *tile:members)
                if(!tileSees(*tile,centerOf(*tile,sums[tile->group])))cut.push_back(tile);
            if(cut.empty())break;
            for(SurfaceLight *tile:cut) {
                float w=std::max(tile->strength,0.001f);
                auto &sum=sums[tile->group];sum[0]-=tile->x*w;sum[1]-=tile->y*w;sum[2]-=tile->z*w;sum[3]-=w;
            }
            if(pass<3)seed(cut,seeds.size(),true);
            else for(SurfaceLight *tile:cut) {
                float w=std::max(tile->strength,0.001f);
                tile->group=(int)seeds.size();seeds.push_back(tile);sums.push_back({tile->x*w,tile->y*w,tile->z*w,w});
            }
        }
        for(const SurfaceLight *tile:members)surfaceGroups[tile->key]=tile->group;
    }
}
SurfaceLightKey surfaceCellOf(const SurfaceLight &tile) {
    SurfaceLight grouped=tile;
    auto known=surfaceGroups.find(tile.key);
    grouped.group=known!=surfaceGroups.end()?known->second:0;
    return surfaceCell(grouped);
}
// Merged emissive lights, kept apart where walls divide their tiles.
std::vector<SurfaceLight> mergedSurfaceLights(std::vector<SurfaceLight> tiles) {
    groupSurfaceLights(tiles);
    return mergeSurfaceLights(tiles);
}
// How strongly a sector's glowing textures light, from its light level: the
// mapper's stand-in for its lamps. A light strip in a 144 sector beside a 128
// room (Doom 2 MAP02's computer room) was meant as a dim fixture, not one
// that floods the room. Strength rises with the square of the level from 96
// to 208 (144: 18%, 160: 33%, 192: 73%), so dim lamps barely reach past the
// sector light and lamps from 208 up shine in full. Flickering sectors
// count at their peak (their light thinker's maxlight), read once per level
// with the low they drop to, so a save loaded mid-flicker lights like a
// fresh start.
struct LampRange { int low,peak; bool flickers,smooth,lamps;
                   int lit=0;         // the level its lamps shine by: the peak, or where a switch left it (lampLevelsFollow)
                   bool late=false; };// a swing begun after the level started
static std::vector<LampRange> lampRanges;
// The sectors switched since the re-bake last took them (takeSwitchedLampSectors).
static std::vector<int> switchedSectors;
// Changes whenever a lamp's lit level does (readLampRanges, lampLevelsFollow):
// the tiles' strengths follow it (surface_light_keep.cpp).
static unsigned litSerial=0;
unsigned lampLevelSerial() {return litSerial;}
// A glowing texture other than a screen: a lamp the sector's swing is for.
static bool isLamp(const Image &image) {return image.emissionWeight>0&&image.screens.empty()&&!image.indicator;}
// Whether a flickering sector shows a lamp texture: on its floor or
// ceiling, or on the wall sections of its sides as the map starts.
static void findLamps() {
    for(int i=0;i<numsectors;++i)for(int ceiling=0;ceiling<2;++ceiling) {
        int flat=ceiling?sectors[i].ceilingpic:sectors[i].floorpic;
        if(lampRanges[i].flickers&&flat!=skyflatnum&&isLamp(lumpImage(firstflat+flattranslation[flat],true)))lampRanges[i].lamps=true;
    }
    for(int i=0;i<numlines;++i)for(int side=0;side<2;++side) {
        if(lines[i].sidenum[side]<0)continue;
        const side_t &s=sides[lines[i].sidenum[side]];
        int index=int(s.sector-sectors);
        if(!lampRanges[index].flickers||lampRanges[index].lamps)continue;
        const sector_t *back=lines[i].sidenum[side^1]>=0?sides[lines[i].sidenum[side^1]].sector:nullptr;
        int shown[3]={s.midtexture,
                      back&&back->ceilingheight<s.sector->ceilingheight?s.toptexture:0,
                      back&&back->floorheight>s.sector->floorheight?s.bottomtexture:0};
        for(int tex:shown)if(tex>0&&isLamp(wallImage(texturetranslation[tex])))lampRanges[index].lamps=true;
    }
}
static void readLampRanges() {
    if(lampRanges.size()==(size_t)numsectors)return;
    ++litSerial;
    lampRanges.resize(numsectors);
    switchedSectors.clear();
    for(int i=0;i<numsectors;++i)lampRanges[i]={sectors[i].lightlevel,sectors[i].lightlevel,false,false,false};
    Game_LightSwings([](int sector,int low,int high,int smooth,void*) {
        if(sector<0||sector>=numsectors)return;
        LampRange &range=lampRanges[sector];
        range={low,std::max(range.peak,high),true,smooth!=0,false};
    },nullptr);
    for(LampRange &range:lampRanges)range.lit=range.peak;
    findLamps();
}
static float lampLevel(int sector) {
    readLampRanges();
    if(sector<0||sector>=numsectors)return 1;
    // F4 "Light by logic" (a test): a lamp shines by what it is, not by the level its mapper gave
    // the room, every one in full; only a switch or a trap that took the light since still dims it.
    if(lightByLogic()) {
        float left=std::clamp(lampRanges[sector].lit/(float)std::max(1,lampRanges[sector].peak),0.0f,1.0f);
        return left*left;
    }
    float f=std::clamp((lampRanges[sector].lit-96)/112.0f,0.0f,1.0f);
    return f*f;
}
// Whole-level lighting: a light switch, or a trap that takes the light, is the
// lamps going off. The lamps of a sector that does not swing shine by its
// level as it stands, by the rule that set them at the level's start
// (lampLevel). True when any sector's changed; the re-bake follows
// (relight.cpp). A swing begun since (a line that starts a strobe) is no
// switch and is left alone.
std::vector<int> takeSwitchedLampSectors() {std::vector<int> taken;taken.swap(switchedSectors);return taken;}
bool lampLevelsFollow() {
    readLampRanges();
    if(settings.lightModel!=1)return false;
    bool changed=false,looked=false;
    for(int i=0;i<numsectors;++i) {
        LampRange &range=lampRanges[i];
        if(range.flickers||range.late||range.lit==sectors[i].lightlevel)continue;
        if(!looked) {
            looked=true;
            Game_LightSwings([](int sector,int,int,int,void*) {
                if(sector>=0&&sector<numsectors&&!lampRanges[sector].flickers)lampRanges[sector].late=true;
            },nullptr);
            if(range.late)continue;
        }
        range.lit=sectors[i].lightlevel;changed=true;switchedSectors.push_back(i);
    }
    if(changed)++litSerial;
    return changed;
}
// Lamps in a flickering sector follow it. Blinking and strobing sectors
// switch them, as a shot-out lamp sputters: out while the sector stands in
// the lower half of its swing, their glowing texels dead (addBrokenWall,
// addBrokenFlat). MAP02's strips strobing between 128 and 144 stay out and
// flash on for 5 tics in 40. Glowing and fire-flickering sectors fade them
// with their swing instead, glow and all (lampGlow): E1M2's armor alcove
// (sector 28) pulses. Their baked light follows by flicker group
// (assignLampGroups), and the sector itself keeps its low (lampLightLevel).
// The swing is the lamps' and not the room's power: screens beside them
// stay on. A sector whose only glowing textures are screens was drawn for
// them, so there the screens are what flickers.
bool lampFlickers(int sector) {
    readLampRanges();
    return sector>=0&&sector<numsectors&&lampRanges[sector].flickers;
}
bool lampFlickers(int sector,const Image &image) {
    return lampFlickers(sector)&&(image.screens.empty()||!lampRanges[sector].lamps);
}
float lampShine(int sector) {
    if(!lampFlickers(sector))return 1;
    const LampRange &range=lampRanges[sector];
    int now=sectors[sector].lightlevel;
    if(range.smooth)return std::clamp((now-range.low)/(float)(range.peak-range.low),0.0f,1.0f);
    return now*2<range.low+range.peak?0.0f:1.0f;
}
bool lampOut(int sector,const Image &image) {return lampFlickers(sector,image)&&!lampRanges[sector].smooth&&lampShine(sector)<=0;}
// A sector's steady light level: its own, or the top of its light swing.
int lampPeakLevel(int sector) {
    readLampRanges();
    return sector>=0&&sector<numsectors?lampRanges[sector].peak:255;
}
int lampLightLevel(const sector_t *sector) {
    int index=int(sector-sectors);
    if(!lampGroupSector(index))return sector->lightlevel;
    return std::min<int>(sector->lightlevel,lampRanges[index].low);
}
void lampGlow(std::vector<Vertex> &out,size_t first,const sector_t *sector,const Image &image) {
    int index=int(sector-sectors);
    if(!lampFlickers(index,image)||!lampRanges[index].smooth)return;
    float shine=lampShine(index);
    if(shine>=1)return;
    unsigned alpha=(unsigned)std::lround(shine*255);
    for(size_t n=first;n<out.size();++n)out[n].lampTint=(out[n].lampTint&0xFFFFFFu)|alpha<<24;
}
static void surfaceLight(const SurfaceLightKey &key,int sector,float x,float y,float z,const Image &image,int facing,float radius=224,float extent=0,
                         float crowd=1,int levelSector=-1) {
    if(!settings.emissive || image.emissionWeight==0 || tileDark(key)) return;
    // Lamps too dim to light stay listed (strength 0), and so do lamps
    // switched off: shots still find them.
    // Whole-level lighting: a strongly coloured lamp shines a little less than a white one of the
    // same paint. Its colour is kept at full in its brightest channel, which for blue is nearly
    // all there is of it, and a blue lamp so lit its room as hard as a white one would, in blue alone.
    float coloured=settings.lightModel==1?0.45f+0.55f*std::sqrt(std::clamp(luminance(image.emissionColor.data()),0.0f,1.0f)):1.0f;
    SurfaceLight light={key,x,y,z,radius,1.65f*image.emissionWeight*lampLevel(levelSector>=0?levelSector:sector)*crowd*coloured,image.emissionColor,facing,extent};
    light.levelSector=levelSector>=0?levelSector:sector;
    if(lampFlickers(sector,image)) {light.flickerSector=sector;light.shine=lampShine(sector);}
    surfaceLights.push_back(light);
}
// A flat lamp lights from the glow the sector shows of each repeat of its picture, as a wall piece
// does: the glowing texels inside its floor (ceiling) pieces, their middle and their share of the
// repeat's glow. It lit only from the repeat's glow centre, where that fell inside the sector: a
// small panel (BTSX's 16 by 64 strips, 32 by 32 lamps, 320 by 16 bars) that held none glowed in
// full and lit nothing, about half of BTSX's lamp flats, and one that held one lit as a whole tile.
static const std::vector<FlatLightSample> &flatSamples(int sectorIndex,int lump,const Image &image) {
    auto key=std::make_tuple(sectorIndex,lump,&image);
    auto cached=flatLightSamples.find(key);
    if(cached!=flatLightSamples.end()) return cached->second;
    const int w=image.width,h=image.height;
    std::vector<FlatLightSample> result;
    if(w<=0||h<=0)return flatLightSamples.emplace(key,std::move(result)).first->second;
    const bool masked=image.emission.size()==(size_t)w*h;
    auto glowAt=[&](int tx,int ty) {return masked?(float)image.emission[(size_t)ty*w+tx]:255.0f;};
    float whole=0;
    for(int ty=0;ty<h;++ty)for(int tx=0;tx<w;++tx)whole+=glowAt(tx,ty);
    if(whole<=0)return flatLightSamples.emplace(key,std::move(result)).first->second;
    struct Sum { double glow=0,x=0,y=0; };
    std::map<std::pair<int,int>,Sum> repeats;
    for(int leaf:sectorFloors[sectorIndex]) {
        const auto &poly=floors[leaf];if(poly.size()<3) continue;
        const auto &bounds=floorBounds[leaf];
        // Texel centres inside the piece (convex: the same side of every edge), repeat by repeat.
        int x0=(int)std::floor(bounds[0]),x1=(int)std::ceil(bounds[2]),y0=(int)std::floor(-bounds[3]),y1=(int)std::ceil(-bounds[1]);
        for(int ty=y0;ty<y1;++ty)for(int tx=x0;tx<x1;++tx) {
            Point p={tx+0.5f,-(ty+0.5f)};
            if(p.x<bounds[0]||p.x>bounds[2]||p.y<bounds[1]||p.y>bounds[3])continue;
            bool positive=false,negative=false;
            for(size_t n=0;n<poly.size()&&!(positive&&negative);++n) {
                Point a=poly[n],b=poly[(n+1)%poly.size()];
                float cross=(b.x-a.x)*(p.y-a.y)-(b.y-a.y)*(p.x-a.x);
                positive|=cross>0.01f;negative|=cross<-0.01f;
            }
            if(positive&&negative)continue;
            int u=(int)std::floor((float)tx/w),v=(int)std::floor((float)ty/h);
            float g=glowAt(tx-u*w,ty-v*h);
            if(g<=0)continue;
            Sum &s=repeats[{u,v}];s.glow+=g;s.x+=g*p.x;s.y+=g*p.y;
        }
    }
    for(const auto &[uv,s]:repeats) {
        float share=(float)std::min(1.0,s.glow/whole);
        if(share<0.05f)continue;   // a sliver of glow at a piece's edge, as walls skip theirs
        result.push_back({{(float)(s.x/s.glow),(float)(s.y/s.glow)},uv.first,uv.second,share});
    }
    return flatLightSamples.emplace(key,std::move(result)).first->second;
}
void collectFlatLights() {
    if(!settings.emissive) return;
    for(int i=0;i<numsectors;++i) for(int ceiling=0;ceiling<2;++ceiling) {
        const sector_t &sector=sectors[i];int flat=ceiling?sector.ceilingpic:sector.floorpic;
        if(flat==skyflatnum)continue;
        // Its own frame, not the one showing: a liquid's frames differ in how much of them glows,
        // and the room jumped with each, 9% every 8 tics in E1M1's nukage. Its drawn glow still crossfades.
        int lump=firstflat+flat,grey=0,glow=8;
        // Phobos: a pool icing over glows from its stilled frame, then its frozen one as the glow dies.
        bool frozen=!ceiling&&frozenLook(i,grey,glow),still=!ceiling&&!frozen&&poolIce(i).ice>0;
        const Image &image=frozen?frozenFlat(lump,grey,glow):still?stillFlat(lump):litPaint(i,ceiling)?litPaintFlat(lump):lumpImage(lump,true);
        if(image.emissionWeight==0)continue;
        float z=sectorHeight(&sector,ceiling)+(ceiling?-8:8);
        for(const auto &sample:flatSamples(i,lump,image))
            surfaceLight({0,i,ceiling,sample.u,sample.v},i,sample.point.x,sample.point.y,z,image,ceiling,256,0,sample.share);
    }
}
void collectSurfaceLights() {
    uint64_t now=SDL_GetTicksNS();
    float seconds=surfaceLightTime?(now-surfaceLightTime)/1e9f:1.0f/60;
    surfaceLightTime=now;
    lightKind=bakeOnlyActive?I_RENDER3D_LIGHT_FOG:I_RENDER3D_LIGHT_SURFACE;
    if(bakeOnlyActive) {
        // The bake holds these lights; the nearest static lights stay as
        // fog-only lights so the glow around torches and pools remains.
        surfaceSelection.clear();
        if(!settings.fog||!lampsInAir())return;   // (the lamps' glow in the fog: lights.cpp)
        // As their dynamic copies shine: ahead of their wall only (panelNormal), and dimmed or
        // out with a flickering or shot-out lamp (shine). As full spheres at full strength
        // they hazed up the air on both sides of every lamp wall.
        if(settings.emissive)for(const auto &light:keptMergedLights()) {
            if(light.strength<=0||light.shine<=0)continue;
            auto n=panelNormal(light);
            staticFog.push_back({light.x,light.y,light.z,light.radius,light.strength*light.shine,light.color,
                                 {std::min(light.extent,light.radius),n[0],n[1],0}});
        }
        std::vector<std::pair<float,size_t>> scored;
        for(size_t n=0;n<staticFog.size();++n) {
            const StaticFog &f=staticFog[n];
            float distance=std::hypot(f.x-surfaceEye[0],f.y-surfaceEye[1]);
            if(distance<=f.radius+512)scored.emplace_back(f.strength/(1+distance/128),n);
        }
        std::sort(scored.begin(),scored.end(),[](const auto &a,const auto &b){return a.first>b.first;});
        for(size_t n=0;n<std::min(size_t(4),scored.size())&&flashes.count<maxLights;++n) {
            const StaticFog &f=staticFog[scored[n].second];
            appendLight(f.x,f.y,f.z,f.radius,f.strength,f.color,nullptr,0.75f,false,0,f.spot);
            fogOnly[flashes.count-1]=true;
        }
        return;
    }
    if(!settings.emissive) {surfaceSelection.clear();return;}
    surfaceSelection.capacity=settings.fewerSurfaceLights?8:24;
    static std::vector<SurfaceLight> lit;
    lit=keptMergedLights();
    lit.erase(std::remove_if(lit.begin(),lit.end(),[](const SurfaceLight &l){return l.strength<=0;}),lit.end());
    surfaceSelection.update(lit,surfaceEye,seconds);
    // Surface lights reach a short way, but walls still stop them: the bake
    // subtracts only their flat share, so their gloss would otherwise show on
    // shiny surfaces through walls. The F4 Lighting switch skips the tests.
    // A flickering lamp's copy dims and goes out with its baked light.
    for(const auto &slot:surfaceSelection.slots) {
        const auto &p=slot.light;
        if(p.shine<=0)continue;
        auto n=panelNormal(p);
        appendLight(p.x,p.y,p.z,p.radius,p.strength*slot.gain*p.shine,p.color,nullptr,0.35f,!settings.unoccludedSurfaceLights,
                    bakedLightsActive?1.0f:0,{std::min(p.extent,p.radius),n[0],n[1],0});
    }
}
// How much glowing wall is round a point, as glowing area (texels that glow, in square units) within
// about 384 units, from the map as it starts. A lamp strip or a fire wall's few lines is a fixture and
// lights in full; SIGIL lines whole rooms with fire and red rock (FIREWALA, ROCKRED1), and every 256-unit
// cell of it was a lamp of its own, flooding the room in red. Past glowCrowdRef the wall lights dim by
// the square root, so a room of glow lights about as a room twice its glow would, not N times; the
// walls' own glow, drawn on them, stays.
constexpr float glowCrowdCell=64,glowCrowdRadius=384,glowCrowdRef=32000;
static std::vector<float> glowCrowd;
static unsigned glowCrowdLevel=~0u;
static float glowCrowdX,glowCrowdY;
static int glowCrowdW,glowCrowdH;
static void buildGlowCrowding() {
    glowCrowdLevel=r_levelserial;
    float minX=1e30f,minY=1e30f,maxX=-1e30f,maxY=-1e30f;
    for(int i=0;i<numvertexes;++i) {
        float vx=units(vertexes[i].x),vy=units(vertexes[i].y);
        minX=std::min(minX,vx);minY=std::min(minY,vy);maxX=std::max(maxX,vx);maxY=std::max(maxY,vy);
    }
    if(numvertexes==0)minX=minY=maxX=maxY=0;
    glowCrowdX=minX;glowCrowdY=minY;
    glowCrowdW=(int)((maxX-minX)/glowCrowdCell)+2;glowCrowdH=(int)((maxY-minY)/glowCrowdCell)+2;
    std::vector<float> area((size_t)glowCrowdW*glowCrowdH,0);
    auto add=[&](const line_t &line,int tex,float height) {
        if(tex<=0||height<=0)return;
        const Image &image=wallImage(tex);
        if(image.emissionWeight<=0)return;
        float ax=units(line.v1->x),ay=units(line.v1->y),bx=units(line.v2->x),by=units(line.v2->y),len=std::hypot(bx-ax,by-ay);
        int steps=std::max(1,(int)std::ceil(len/32));
        float each=image.emissionCoverage*len*height/steps;
        for(int k=0;k<steps;++k) {
            float t=(k+0.5f)/steps;
            int cx=(int)((ax+(bx-ax)*t-glowCrowdX)/glowCrowdCell),cy=(int)((ay+(by-ay)*t-glowCrowdY)/glowCrowdCell);
            area[(size_t)cy*glowCrowdW+cx]+=each;
        }
    };
    for(int i=0;i<numlines;++i)for(int side=0;side<2;++side) {
        const line_t &line=lines[i];
        if(line.sidenum[side]<0)continue;
        const side_t &s=sides[line.sidenum[side]];
        const sector_t *front=s.sector,*back=line.sidenum[side^1]>=0?sides[line.sidenum[side^1]].sector:nullptr;
        float floor=units(front->floorheight),ceiling=units(front->ceilingheight);
        if(!back) {add(line,s.midtexture,ceiling-floor);continue;}
        float backFloor=units(back->floorheight),backCeiling=units(back->ceilingheight);
        if(!(front->ceilingpic==skyflatnum&&back->ceilingpic==skyflatnum))add(line,s.toptexture,ceiling-backCeiling);
        add(line,s.bottomtexture,backFloor-floor);
        if(s.midtexture>0)add(line,s.midtexture,std::min((float)wallImage(s.midtexture).height,std::min(ceiling,backCeiling)-std::max(floor,backFloor)));
    }
    // A tent round each cell, out to glowCrowdRadius, in x and then y.
    int reach=(int)(glowCrowdRadius/glowCrowdCell);
    std::vector<float> across(area.size(),0);glowCrowd.assign(area.size(),0);
    for(int y=0;y<glowCrowdH;++y)for(int x=0;x<glowCrowdW;++x) {
        float sum=0;
        for(int d=-reach;d<=reach;++d)if(x+d>=0&&x+d<glowCrowdW)sum+=area[(size_t)y*glowCrowdW+x+d]*(1-std::abs(d)/(reach+1.0f));
        across[(size_t)y*glowCrowdW+x]=sum;
    }
    for(int y=0;y<glowCrowdH;++y)for(int x=0;x<glowCrowdW;++x) {
        float sum=0;
        for(int d=-reach;d<=reach;++d)if(y+d>=0&&y+d<glowCrowdH)sum+=across[(size_t)(y+d)*glowCrowdW+x]*(1-std::abs(d)/(reach+1.0f));
        glowCrowd[(size_t)y*glowCrowdW+x]=sum;
    }
}
// The strength a wall tile's light keeps where glow crowds (1: a fixture, in full).
static float glowCrowding(float x,float y) {
    if(glowCrowdLevel!=r_levelserial)buildGlowCrowding();
    float fx=(x-glowCrowdX)/glowCrowdCell-0.5f,fy=(y-glowCrowdY)/glowCrowdCell-0.5f;
    int x0=std::clamp((int)std::floor(fx),0,glowCrowdW-1),y0=std::clamp((int)std::floor(fy),0,glowCrowdH-1);
    int x1=std::min(x0+1,glowCrowdW-1),y1=std::min(y0+1,glowCrowdH-1);
    float tx=std::clamp(fx-x0,0.0f,1.0f),ty=std::clamp(fy-y0,0.0f,1.0f);
    auto cell=[&](int cx,int cy){return glowCrowd[(size_t)cy*glowCrowdW+cx];};
    float crowd=(cell(x0,y0)*(1-tx)+cell(x1,y0)*tx)*(1-ty)+(cell(x0,y1)*(1-tx)+cell(x1,y1)*tx)*ty;
    return crowd>glowCrowdRef?std::sqrt(glowCrowdRef/crowd):1.0f;
}
// Each glowing image's glow summed over every rectangle from its top left corner ((width+1) by
// (height+1), whole numbers, 64-bit so no texture size overflows them): a part's share in four
// lookups, the same share to the bit. Summing the texels themselves for every piece that shows
// part of a repeat cost 1.9 ms each time the tiles were collected (E1M7, about a hundred such
// pieces), and they are collected every frame a lift beside a lamp moves.
// Kept by image while its glow is the same: the same buffer, size and glow centre and coverage
// (an image made anew, as F4 Re-brick does, may land where the old one was; its glow's own
// numbers tell them apart). Dropped with the level's tiles.
struct GlowSums {
    const byte *data=nullptr;size_t size=0;std::array<float,3> shape={};
    std::vector<uint64_t> sums;
};
static std::unordered_map<const Image*,GlowSums> glowSums;
static const std::vector<uint64_t> &glowSumsOf(const Image &image) {
    GlowSums &kept=glowSums[&image];
    std::array<float,3> shape={image.emissionU,image.emissionV,image.emissionCoverage};
    if(kept.data!=image.emission.data()||kept.size!=image.emission.size()||kept.shape!=shape||
       kept.sums.size()!=(size_t)(image.width+1)*(image.height+1)) {
        int w=image.width,h=image.height;
        kept.data=image.emission.data();kept.size=image.emission.size();kept.shape=shape;
        kept.sums.assign((size_t)(w+1)*(h+1),0);
        for(int y=0;y<h;++y) {
            uint64_t row=0;
            for(int x=0;x<w;++x) {
                row+=image.emission[(size_t)y*w+x];
                kept.sums[(size_t)(y+1)*(w+1)+x+1]=kept.sums[(size_t)y*(w+1)+x+1]+row;
            }
        }
    }
    return kept.sums;
}
GlowTiles glowTiles(const Image &image,float u,float len,float anchor,float bottom,float top) {
    float w=(float)image.width,h=(float)image.height;
    GlowTiles t;
    t.firstU=(int)std::ceil((u-image.emissionU)/w);t.lastU=(int)std::floor((u+len-image.emissionU)/w);
    t.firstV=(int)std::ceil((anchor-top-image.emissionV)/h);t.lastV=(int)std::floor((anchor-bottom-image.emissionV)/h);
    t.share=1;t.missU=t.firstU>t.lastU;t.missV=t.firstV>t.lastV;
    if(!t.missU&&!t.missV)return t;
    if(image.emission.size()!=(size_t)image.width*image.height)return t;
    if(t.missU)t.firstU=t.lastU=(int)std::lround((u+len*0.5f-image.emissionU)/w);
    if(t.missV)t.firstV=t.lastV=(int)std::lround((anchor-(top+bottom)*0.5f-image.emissionV)/h);
    // The part of that repeat on the piece, in its texels.
    int x0=0,x1=image.width,y0=0,y1=image.height;
    if(t.missU) {x0=std::clamp((int)std::floor(u-t.firstU*w),0,image.width);x1=std::clamp((int)std::ceil(u+len-t.firstU*w),0,image.width);}
    if(t.missV) {y0=std::clamp((int)std::floor(anchor-top-t.firstV*h),0,image.height);y1=std::clamp((int)std::ceil(anchor-bottom-t.firstV*h),0,image.height);}
    x1=std::max(x1,x0);y1=std::max(y1,y0);
    const std::vector<uint64_t> &sums=glowSumsOf(image);
    auto at=[&](int x,int y){return (double)sums[(size_t)y*(image.width+1)+x];};
    double all=at(image.width,image.height),shown=at(x1,y1)-at(x0,y1)-at(x1,y0)+at(x0,y0);
    t.share=all>0?(float)(shown/all):0;
    if(t.share<0.05f) {t.firstU=t.firstV=1;t.lastU=t.lastV=0;}
    return t;
}
fixed_t lampSideOffset(int side) {
    static std::vector<fixed_t> offsets;static unsigned level=~0u;
    if(level!=r_levelserial||offsets.size()!=(size_t)numsides) {
        level=r_levelserial;offsets.resize(numsides);
        for(int i=0;i<numsides;++i)offsets[i]=sides[i].textureoffset;
    }
    return side>=0&&side<numsides?offsets[side]:0;
}
void wallLights(const line_t &line,int side,Point a,Point b,float bottom,float top,int tex,float anchor,int span) {
    if(!settings.emissive||tex<=0||top<=bottom)return;
    int grey=0;float glow=1;
    bool frozen=wallImage(texturetranslation[tex]).emissionWeight>0&&frozenLookBeside(line,grey,glow);
    const Image &image=frozen?frozenWall(texturetranslation[tex],grey,(int)std::lround(glow*8)):wallImage(texturetranslation[tex]);
    float u=units(lampSideOffset(line.sidenum[side])),len=std::hypot(b.x-a.x,b.y-a.y);
    if(image.emissionWeight<=0||len<=0)return;
    float nx=(b.y-a.y)/len,ny=-(b.x-a.x)/len;
    int facing=2+((int)std::lround(std::atan2(ny,nx)/(float)(M_PI/4))+8)%8;
    // A piece that shows a glow without its centre is lit from its own middle, by the share it shows
    // (glowTiles): the end of a light grid under a low ceiling glowed and blinked and lit nothing.
    const GlowTiles tiles=glowTiles(image,u,len,anchor,bottom,top);
    int stepV=std::max(1,64/image.height);
    // A fixture on a step or a lowered block (an upper or lower piece) is that block's: it
    // shines by the brighter of the two sectors. MAP03's strip-lit pillar stands in a room
    // at 112 and is itself at 144; by the room's level alone it glowed and lit nothing.
    int own=int(sides[line.sidenum[side]].sector-sectors),levelSector=own;
    if(line.backsector&&tex!=sides[line.sidenum[side]].midtexture) {
        int other=int((sides[line.sidenum[side]].sector==line.frontsector?line.backsector:line.frontsector)-sectors);
        if(lampLevel(other)>lampLevel(own))levelSector=other;
    }
    for(int tileU=tiles.firstU;tileU<=tiles.lastU;tileU+=std::max(1,64/image.width)) {
        float along=tiles.missU?len*0.5f:image.emissionU+tileU*image.width-u,t=along/len;
        for(int tileV=tiles.firstV;tileV<=tiles.lastV;tileV+=stepV) {
            // Each sample stands for the rows of tiles it skips, within the wall piece.
            float z=tiles.missV?(top+bottom)*0.5f:anchor-image.emissionV-tileV*image.height;
            float extent=std::max(0.0f,std::min({image.height*stepV*0.5f,top-z,z-bottom}));
            float x=a.x+(b.x-a.x)*t+nx*DOOM_PANEL_OFFSET,y=a.y+(b.y-a.y)*t+ny*DOOM_PANEL_OFFSET;
            surfaceLight({1,(int)(&line-lines),side,tileU,tileV,span},own,
                x,y,z,image,facing,224,extent,glowCrowding(x,y)*tiles.share,levelSector);
        }
    }
}
void clearSurfaceLights() {
    surfaceLights.clear();surfaceSelection.clear();flatLightSamples.clear();surfaceGroups.clear();lampRanges.clear();surfaceLightTime=0;
    glowSums.clear();
    ++groupSerial;++litSerial;forgetKeptSurfaceLights();
}
} // namespace doom3d
