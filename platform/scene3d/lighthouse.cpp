/* Lighthouse beams (PLAN-lighthouse.md). BTSX E2 MAP01 paints its lighthouse's light on the sea
   as sector light: four wide lobes of water at light 512 with a glow (special 8), running out from
   the tower. With only logical lights that was nothing. Here the lantern shines them for real:
   one square spot light per lobe from the tower's window (the windows are square), aimed down the
   lobe the mapper drew,
   breathing with the glow, and a beam of light in the air along each. Found from the map's data
   at load (findLighthouses): a liquid sector under the sky whose light swings to past full (over
   255; Doom's glow and flickers), whose own lines carry glowing art high above its water. Nothing in the playsim. */
#include "internal.h"

namespace doom3d {
namespace {
// origin: where the beam leaves the tower, at the window (its light and its shaft start there);
// spread: the tangent of its square's half-width (the windows are square); length: to the middle
// of its water.
struct Beam { float origin[3],axis[3],spread,reach,length; };
struct Lighthouse {
    int sector=-1;
    float lantern[3]={};
    float window=48;   // the window's half-height: half the glowing band that shows
    std::vector<int> walls;   // the tower's walls: solid, or to a sector standing high over the water
    float low=0;   // the glow's darkest level (its darkest neighbour's, as Doom's glow runs)
    std::vector<Beam> beams;
};
std::vector<Lighthouse> lighthouses;
const std::array<float,3> lampColor={1.0f,0.93f,0.74f};   // white-yellow, a lighthouse lamp
constexpr float beamStrength=2.6f;

// The lantern: the glow-weighted middle of the glowing wall pieces on the sector's own lines
// standing at least 256 units over its water. False when there are none.
bool findLantern(int s,float lantern[3],float &window) {
    const sector_t &sector=sectors[s];
    const float water=units(sector.floorheight);
    double sum[3]={},weight=0;float lowest=1e9f,highest=-1e9f;
    for(int n=0;n<sector.linecount;++n) {
        const line_t &line=*sector.lines[n];
        for(int side=0;side<2;++side) for(int section=0;section<3;++section) {
            WallSpan span;
            if(!wallSpan(line,side,section,span)||span.texture<=0)continue;
            const Image &image=wallImage(texturetranslation[span.texture]);
            if(image.emissionWeight<=0||image.emissionCoverage<=0)continue;
            // The part of it that shows: a piece runs its whole sector's height, but the sectors met
            // at its ends hide all of it but the gap between their floor and ceiling (BTSX's lantern:
            // four lamp walls from the sea to the sky, seen only where the tower's top room is open,
            // 1600 to 1792).
            // Asked of the bake map: rays straight out from the middle of the piece's face, every 8
            // units up, and the heights where they get out of the tower (600 units clear) show.
            float length=std::hypot(span.b.x-span.a.x,span.b.y-span.a.y);
            if(length<1||bakeMap.sectors.size()!=(size_t)numsectors)continue;
            float nx=(span.b.y-span.a.y)/length,ny=-(span.b.x-span.a.x)/length;   // the side's own face
            float mx=(span.a.x+span.b.x)/2+nx*2,my=(span.a.y+span.b.y)/2+ny*2;
            int from=(int)(R_PointInSubsector((fixed_t)(mx*FRACUNIT),(fixed_t)(my*FRACUNIT))->sector-sectors);
            const float out[3]={nx,ny,0};
            for(float z=std::max(span.bottom,water+256)+4;z<span.top;z+=8) {
                if(!traceRay(bakeMap,from,mx,my,z,out,600,SkyCeiling::open))continue;
                double w=image.emissionCoverage*length;
                sum[0]+=w*mx;sum[1]+=w*my;sum[2]+=w*z;weight+=w;
                lowest=std::min(lowest,z);highest=std::max(highest,z);
            }
        }
    }
    if(weight<=0)return false;
    for(int c=0;c<3;++c)lantern[c]=(float)(sum[c]/weight);
    window=std::clamp((highest-lowest+8)/2,16.0f,96.0f);
    return true;
}
// The beams from the sector's own water: its map cells binned by direction round the lantern,
// each peak a beam aimed at its cells' middle, the cone wide enough for most of them.
void findBeams(Lighthouse &house) {
    const int s=house.sector;
    const float water=units(sectors[s].floorheight);
    struct Cell { float x,y,azimuth,distance; };
    std::vector<Cell> cells;
    for(int y=0;y<mapHeight;++y)for(int x=0;x<mapWidth;++x) {
        if(seamCells[(size_t)y*mapWidth+x].own!=s)continue;
        float px=mapOrigin[0]+(x+0.5f)*mapCell,py=mapOrigin[1]+(y+0.5f)*mapCell;
        float dx=px-house.lantern[0],dy=py-house.lantern[1];
        cells.push_back({px,py,std::atan2(dy,dx),std::hypot(dx,dy)});
    }
    if(cells.size()<16)return;
    constexpr int bins=72;
    std::array<float,bins> count={};
    auto binOf=[&](float azimuth){return ((int)std::floor((azimuth+(float)doomPi)/(2*(float)doomPi)*bins)%bins+bins)%bins;};
    for(const Cell &c:cells)count[binOf(c.azimuth)]+=1;
    std::array<float,bins> smooth={};
    for(int b=0;b<bins;++b)for(int d=-2;d<=2;++d)smooth[b]+=count[(b+d+bins)%bins]*(3-std::abs(d));
    float most=*std::max_element(smooth.begin(),smooth.end());
    // Peaks, then each one's cells: those whose bin climbs to it.
    std::vector<int> peakOf(bins,-1),peaks;
    for(int b=0;b<bins;++b) {
        float v=smooth[b];
        if(v>=most*0.25f&&v>=smooth[(b+1)%bins]&&v>smooth[(b+bins-1)%bins])peaks.push_back(b);
    }
    if(peaks.empty())return;
    for(int b=0;b<bins;++b) {
        int at=b;
        for(int step=0;step<bins;++step) {
            int up=(at+1)%bins,down=(at+bins-1)%bins,next=smooth[up]>smooth[at]?up:smooth[down]>smooth[at]?down:at;
            if(next==at)break;
            at=next;
        }
        auto found=std::find(peaks.begin(),peaks.end(),at);
        peakOf[b]=found==peaks.end()?-1:(int)(found-peaks.begin());
    }
    for(size_t p=0;p<peaks.size();++p) {
        double sx=0,sy=0;int n=0;float far=0;
        for(const Cell &c:cells)if(peakOf[binOf(c.azimuth)]==(int)p) {sx+=c.x;sy+=c.y;++n;far=std::max(far,c.distance);}
        if(n<8)continue;
        const float target[3]={(float)(sx/n),(float)(sy/n),water};
        Beam beam;
        // Out at the window: along the beam's way across, past the outermost tower wall it crosses.
        float hx=target[0]-house.lantern[0],hy=target[1]-house.lantern[1],hl=std::hypot(hx,hy);
        if(hl<64)continue;
        hx/=hl;hy/=hl;
        float exit=0;
        for(int i:house.walls) {
            const line_t &line=lines[i];
            float ax=units(line.v1->x),ay=units(line.v1->y),ex=units(line.v2->x)-ax,ey=units(line.v2->y)-ay;
            float det=hx*ey-hy*ex;if(std::abs(det)<1e-6f)continue;
            float t=((ax-house.lantern[0])*ey-(ay-house.lantern[1])*ex)/det,u=((ax-house.lantern[0])*hy-(ay-house.lantern[1])*hx)/det;
            if(t>0&&t<600&&u>=0&&u<=1)exit=std::max(exit,t);
        }
        beam.origin[0]=house.lantern[0]+hx*(exit+4);beam.origin[1]=house.lantern[1]+hy*(exit+4);beam.origin[2]=house.lantern[2];
        float to[3]={target[0]-beam.origin[0],target[1]-beam.origin[1],target[2]-beam.origin[2]};
        float length=std::sqrt(to[0]*to[0]+to[1]*to[1]+to[2]*to[2]);
        if(length<64)continue;
        for(int c=0;c<3;++c)beam.axis[c]=to[c]/length;
        // The square: its half-width's tangent, as the shaders square it (lightFalloff), wide enough
        // for nine tenths of its water; the reach, nine tenths of the way to its far water (a stray
        // piece of the sector elsewhere in the map, as BTSX's, falls in some beam's bin).
        const float *a=beam.axis;
        float sl=std::hypot(a[0],a[1])+1e-6f,side[3]={a[1]/sl,-a[0]/sl,0};
        float up[3]={side[1]*a[2],-side[0]*a[2],side[0]*a[1]-side[1]*a[0]};
        std::vector<float> spreads,distances;
        for(const Cell &c:cells)if(peakOf[binOf(c.azimuth)]==(int)p) {
            float d[3]={c.x-beam.origin[0],c.y-beam.origin[1],water-beam.origin[2]};
            float along=d[0]*a[0]+d[1]*a[1]+d[2]*a[2];
            if(along<=1)continue;
            spreads.push_back(std::max(std::abs(d[0]*side[0]+d[1]*side[1]),std::abs(d[0]*up[0]+d[1]*up[1]+d[2]*up[2]))/along);
            distances.push_back(std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]));
        }
        if(spreads.size()<8)continue;
        std::sort(spreads.begin(),spreads.end());std::sort(distances.begin(),distances.end());
        beam.spread=std::clamp(spreads[spreads.size()*9/10],0.05f,1.5f);
        // Doom's lights fall off straight to their radius: twice the way keeps half of it at the far
        // water (a lighthouse's lens holds its beam together, unlike a bare lamp).
        beam.reach=distances[distances.size()*9/10]*2.0f;beam.length=length;
        house.beams.push_back(beam);
    }
}
// How far the glow is up now, 0-1, as Doom shows it: levels past 255 look full.
float pulse(const Lighthouse &house) {
    const sector_t &sector=sectors[house.sector];
    float top=255,now=std::min((float)sector.lightlevel,top);
    return top>house.low?std::clamp((now-house.low)/(top-house.low),0.0f,1.0f):1.0f;
}
} // namespace

static unsigned foundFor=~0u;
void findLighthouses() {
    foundFor=r_levelserial;
    lighthouses.clear();
    // The light specials are gone from the sectors once their thinkers run (Doom clears them), and
    // the level swings: the swings say which sectors light changes and between what levels.
    std::vector<std::array<int,2>> swings(numsectors,{-1,-1});
    Game_LightSwings([](int sector,int low,int high,int,void *data) {
        auto &all=*static_cast<std::vector<std::array<int,2>>*>(data);
        if(sector>=0&&(size_t)sector<all.size())all[sector]={low,std::max(all[sector][1],high)};
    },&swings);
    for(int s=0;s<numsectors;++s) {
        const sector_t &sector=sectors[s];
        if(swings[s][1]<=255||sector.ceilingpic!=skyflatnum)continue;
        if((size_t)s>=sectorMist.size()||!sectorMist[s].liquid)continue;
        Lighthouse house;house.sector=s;
        if(!findLantern(s,house.lantern,house.window))continue;
        house.low=(float)std::clamp(swings[s][0],0,254);
        // Its walls: solid ones, or ones to a sector standing high over the water (its top room).
        const float water=units(sector.floorheight);
        for(int i=0;i<numlines;++i) {
            const line_t &line=lines[i];
            bool wall=!line.backsector||units(line.frontsector->floorheight)>water+256||units(line.backsector->floorheight)>water+256;
            if(!wall)continue;
            for(const vertex_t *v:{line.v1,line.v2})
                if(std::hypot(units(v->x)-house.lantern[0],units(v->y)-house.lantern[1])<600) {house.walls.push_back(i);break;}
        }
        findBeams(house);
        if(house.beams.empty())continue;
        fprintf(stderr,"3D lighthouse: sector %d, lantern at %.0f,%.0f,%.0f, %zu beams.\n",s,house.lantern[0],house.lantern[1],house.lantern[2],house.beams.size());
        if(getenv("DERP_LHDEBUG"))for(const Beam &b:house.beams)
            fprintf(stderr,"  beam from %.0f,%.0f,%.0f axis %.2f,%.2f,%.2f spread %.3f reach %.0f length %.0f window %.0f\n",
                    b.origin[0],b.origin[1],b.origin[2],b.axis[0],b.axis[1],b.axis[2],b.spread,b.reach,b.length,house.window);
        lighthouses.push_back(std::move(house));
    }
}
// The beams' light, with the frame's other lights (collectFlashes).
// Once a level, when first asked: the surface maps and the sectors' mist are made by then.
static void ensureFound() {if(foundFor!=r_levelserial&&!seamCells.empty()&&sectorMist.size()==(size_t)numsectors)findLighthouses();}
void lighthouseLights() {
    ensureFound();
    for(const Lighthouse &house:lighthouses) {
        float strength=beamStrength*(0.3f+0.7f*pulse(house));
        for(const Beam &beam:house.beams)
            appendLight(beam.origin[0],beam.origin[1],beam.origin[2],beam.reach,strength,lampColor,nullptr,1.0f,true,0,
                        {beam.axis[0],beam.axis[1],beam.axis[2],1+beam.spread});   // w past 1: a square spot
    }
}
// The beams in the air: ribbons as the sunbeams' (atmosphere.cpp's buildShafts), drawn after them,
// smooth (MODE_SUNBEAM_SMOOTH). Each beam is three, fanned top to bottom through its square, each
// down to the water, so together they span the light it lays there; each as wide as the square
// across, from the window's size at the tower.
void lighthouseRibbons(const Uniforms &camera) {
    ensureFound();
    if(lighthouses.empty()||camera.effects[2]!=0)return;
    const float *eye=camera.eye;
    unsigned seed=0;
    for(const Lighthouse &house:lighthouses) {
        const float glow=0.3f+0.7f*pulse(house),water=units(sectors[house.sector].floorheight);
        for(const Beam &beam:house.beams) {
            const float *a=beam.axis,*o=beam.origin;
            float sl=std::hypot(a[0],a[1])+1e-6f,square[3]={a[1]/sl,-a[0]/sl,0};
            float up[3]={square[1]*a[2],-square[0]*a[2],square[0]*a[1]-square[1]*a[0]};
            for(int k=-1;k<=1;++k) {
                float d[3];
                for(int c=0;c<3;++c)d[c]=a[c]+up[c]*k*0.66f*beam.spread;
                float dl=std::sqrt(d[0]*d[0]+d[1]*d[1]+d[2]*d[2]);
                for(float &v:d)v/=dl;
                if(d[2]>-0.05f)continue;
                float length=std::min((o[2]-water)/-d[2],beam.length*3);
                float mid[3]={o[0]+d[0]*length*0.5f-eye[0],o[1]+d[1]*length*0.5f-eye[1],o[2]+d[2]*length*0.5f-eye[2]};
                float distance=std::sqrt(mid[0]*mid[0]+mid[1]*mid[1]+mid[2]*mid[2]);
                float side[3]={d[1]*mid[2]-d[2]*mid[1],d[2]*mid[0]-d[0]*mid[2],d[0]*mid[1]-d[1]*mid[0]};
                float across=std::sqrt(side[0]*side[0]+side[1]*side[1]+side[2]*side[2]);
                if(across<1e-3f||distance<1)continue;
                for(float &v:side)v/=across;
                float facing=std::min(1.0f,across/distance*2.5f);
                float alpha=1.6f*glow*facing;
                if(alpha<0.02f)continue;
                unsigned mode=MODE_SUNBEAM|MODE_SUNBEAM_SMOOTH|((seed++&255u)<<MODE_SUNBEAM_SEED_SHIFT)|
                              ((unsigned)std::clamp((int)(length/8+0.5f),1,255)<<MODE_SUNBEAM_LENGTH_SHIFT);
                constexpr int pieces=8;
                for(int p=0;p<pieces;++p) {
                    auto vertex=[&](float u,float v) {
                        float t=v*length,width=house.window+beam.spread*t;
                        Vertex out={o[0]+d[0]*t+side[0]*u*width,o[1]+d[1]*t+side[1]*u*width,o[2]+d[2]*t+side[2]*u*width,u,v,alpha,mode};
                        out.red=lampColor[0];out.green=lampColor[1];out.blue=lampColor[2];
                        return out;
                    };
                    float v0=(float)p/pieces,v1=(float)(p+1)/pieces;
                    quad(shaftVertices,vertex(-1,v0),vertex(1,v0),vertex(1,v1),vertex(-1,v1));
                }
            }
        }
    }
}
void lighthousesShutdown() {lighthouses.clear();foundFor=~0u;}
} // namespace doom3d
