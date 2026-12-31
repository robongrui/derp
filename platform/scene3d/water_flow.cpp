/* One water (PLAN-water-flow.md, settings.waterFlow): a level's liquids as connected
   bodies, worked out once at level load from the WAD. Liquid floors join across every
   two-sided line into bodies, whatever the heights; within a body, floors at one
   height joined to each other are a terrace, and water spills from terrace to terrace
   down the steps between them, painted with falling water or not. Falls from the
   ceiling or from dry ledges feed a body; falls onto dry ground drain it. A body with
   no spill, no fall and no current is standing water and stays as it was: still, and
   mirroring the room.
   Water that moves gets a current where the game gave its floor none: toward the edges
   the terrace's water leaves by, away from where water lands in it, as fast as the
   water passing through for its size. It is drawn by the scroll the game's own
   currents use (geometry.cpp), a whole texel at a time with the tics, in one of eight
   directions; it takes the sheen instead of the mirror. Walls of falling water scroll
   their art downward. Nothing here touches the playsim: Heretic's currents still push
   the player where the game says, and nowhere else. */
#include "internal.h"
#include <chrono>

namespace doom3d {
std::vector<std::string> waterMovers();   // water_lips.cpp
namespace {
// Water passing through, in 64-unit widths of spilling edge.
constexpr float widthUnit=64;
// Moving water is drawn at this share of its speed (the game's currents and falls included): at
// full speed it looked sped up (2026-11-25). The push on the player stays the game's.
constexpr float drawnSpeed=0.6f;

struct Spill { int line,side,from,to; float length,drop,discharge; bool painted; Point middle; };
// landings, drains: where falls from walls or dry ledges land in it, and where it pours off onto
// dry ground (the line's middle, the water).
struct Terrace { std::vector<int> sectors; int body; float floor,area=0,supply=0; Point middle{}; std::vector<int> out,in; std::vector<std::pair<Point,float>> landings,drains; };
struct Body { std::vector<int> sectors; int family,terraces=0,authored=0,inferred=0,sources=0,sinks=0,movers=0; bool moving=false; };
// Per sector: its current, authored by the game or inferred here; speed in texels a tic, 0 for none.
struct Current { float dx=1,dy=0,speed=0; bool authored=false; };

std::vector<Body> bodies;
std::vector<WaterLanding> landings;
std::vector<int> landingOfSide;   // line*2+side: index into landings, -1
float landingTypical=1;   // the level's mean water per 64 units of foot
std::vector<Terrace> terraces;
std::vector<Spill> spills;
std::vector<int> bodyOf,terraceOf;
std::vector<Current> currents;
std::vector<float> fallSpeed;   // line*2+side: texels a tic its falling water slides down, 0 for none
// The flags map.cpp set before the flow was known, to put back with the option off.
std::vector<char> wasFlowing,wasReflective;
int appliedFlow=-1;

int liquidFamily(const sector_t &sector) {
    char name[9];memcpy(name,lumpinfo[firstflat+sector.floorpic].name,8);name[8]=0;
    return int(Game_LiquidFlat(name))*2+(Game_HotFlat(name)?1:0);
}
int findRoot(std::vector<int> &root,int i) {
    while(root[i]!=i) {root[i]=root[root[i]];i=root[i];}
    return i;
}
// The game's own current on a sector, as a direction and texels a tic (Game_FlatScroll:
// how far it has moved after four tics, before the flat's 64 texels wrap it).
bool authoredCurrent(int sector,Current &c) {
    int turns,moved;
    if(!Game_FlatScroll(sector,4,&turns,&moved))return false;
    static const float flow[4][2]={{1,0},{0,1},{-1,0},{0,-1}};
    c.dx=flow[turns&3][0];c.dy=flow[turns&3][1];c.speed=moved/4.0f;c.authored=true;
    return true;
}
// The nearest of eight directions: the flat turns by eighths, as Hexen's currents do.
void eighth(float &dx,float &dy) {
    float a=std::round(std::atan2(dy,dx)/(doomPi/4))*(doomPi/4);
    dx=std::cos(a);dy=std::sin(a);
    if(std::abs(dx)<1e-4f)dx=0;
    if(std::abs(dy)<1e-4f)dy=0;
}
// Stage C: the flow over a grid. Each wet cell starts from its sector's current (the game's,
// or the one inferred above before it was turned to an eighth) and the field relaxes: the
// game's currents held, the rest blending into their neighbours, water upstream carrying on
// to the steps below but not back up, and none flowing into a bank (only along it). Floors
// of moving water are cut on the grid and carry the flow at their corners (FlowVertex), so
// the shader moves the flat a whole texel at a time along a field that bends and slows.
constexpr float flowCell=16;
struct FlowVertex { float x,y,fu,fv,churn; };
std::vector<std::vector<FlowVertex>> leafFlow;   // per subsector: triangles, empty for none
int flowCells=0;

// Cut points snapped to 1/64 unit: two leaves cutting their shared edge (from its two ends, or
// from a T-junction point on it) land on the same vertex, so the floor stays watertight. Unsnapped
// they differed in the last bits and hairline cracks showed the sky through moving water.
float snapCut(float v) {return std::round(v*64)/64;}
std::vector<Point> clipAxis(const std::vector<Point> &poly,int axis,float value,bool above) {
    std::vector<Point> out;
    auto inside=[&](Point p){float c=axis?p.y:p.x;return above?c>=value:c<=value;};
    for(size_t n=0;n<poly.size();++n) {
        Point a=poly[n],b=poly[(n+1)%poly.size()];
        bool ia=inside(a),ib=inside(b);
        if(ia)out.push_back(a);
        if(ia!=ib) {
            // From the end with the smaller coordinates, so both leaves along an edge reckon alike.
            Point p=a,q=b;
            if(q.x<p.x||(q.x==p.x&&q.y<p.y))std::swap(p,q);
            float cp=axis?p.y:p.x,cq=axis?q.y:q.x,t=(value-cp)/(cq-cp);
            Point cut={p.x+(q.x-p.x)*t,p.y+(q.y-p.y)*t};
            if(axis)cut={snapCut(cut.x),value};else cut={value,snapCut(cut.y)};
            out.push_back(cut);
        }
    }
    return out;
}
void buildFlowGrid(const std::vector<Point> &rawDirection) {
    leafFlow.assign(numsubsectors,{});flowCells=0;
    float minx=1e9f,miny=1e9f,maxx=-1e9f,maxy=-1e9f;
    for(int s=0;s<numsectors;++s) {
        if(currents[s].speed<=0||s>=(int)sectorFloors.size())continue;
        for(int leaf:sectorFloors[s]) {const auto &b=floorBounds[leaf];minx=std::min(minx,b[0]);miny=std::min(miny,b[1]);maxx=std::max(maxx,b[2]);maxy=std::max(maxy,b[3]);}
    }
    if(minx>maxx)return;
    float cell=flowCell;
    int w=int((maxx-minx)/cell)+2,h=int((maxy-miny)/cell)+2;
    while((size_t)w*h>(1u<<20)) {cell*=2;w=int((maxx-minx)/cell)+2;h=int((maxy-miny)/cell)+2;}
    std::vector<int> owner((size_t)w*h,-1);
    std::vector<Point> base((size_t)w*h,Point{0,0}),flow;
    std::vector<float> pin((size_t)w*h,0),height((size_t)w*h,0);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        float cx=minx+(x+0.5f)*cell,cy=miny+(y+0.5f)*cell;
        int s=int(R_PointInSubsector((fixed_t)(cx*FRACUNIT),(fixed_t)(cy*FRACUNIT))->sector-sectors);
        if(currents[s].speed<=0)continue;
        size_t i=(size_t)y*w+x;
        owner[i]=s;height[i]=units(sectors[s].floorheight);
        base[i]={rawDirection[s].x*currents[s].speed,rawDirection[s].y*currents[s].speed};
        pin[i]=currents[s].authored?0.9f:0.06f;   // the game's currents held: their middles scroll as one
        ++flowCells;
    }
    // The main stream: a steady flow solved once over each terrace (a potential flow). The water
    // reaching a terrace comes in along the lips it spills in over, where falls from walls and
    // ledges land, or over the whole of a headwater; it leaves along the lips it spills out over
    // (each with its share, worked out above) and where it pours onto dry ground; a pool it can't
    // leave takes it in all over. Between them it finds its own way: fast where the way narrows,
    // slow where it spreads, barely moving off to the side of it. Each terrace on its own, so a
    // small grid settles in few passes. Where the game gave no current this is the current; the
    // game's own stay as they are.
    {
        std::vector<float> source(owner.size(),0),phi(owner.size(),0);
        std::vector<std::vector<size_t>> terraceCells(terraces.size());
        for(size_t i=0;i<owner.size();++i)if(owner[i]>=0)terraceCells[terraceOf[owner[i]]].push_back(i);
        auto centre=[&](size_t i){return Point{minx+((i%w)+0.5f)*cell,miny+((i/w)+0.5f)*cell};};
        auto spread=[&](const std::vector<size_t> &cells,float water) {
            if(cells.empty())return;
            for(size_t i:cells)source[i]+=water/cells.size();
        };
        // A terrace's cells within reach of a line (or the nearest, for a lip narrower than a cell).
        auto along=[&](int terrace,Point a,Point b,float radius) {
            std::vector<size_t> out;size_t best=0;float bestD=1e9f;
            float ex=b.x-a.x,ey=b.y-a.y,l2=std::max(ex*ex+ey*ey,1e-6f);
            for(size_t i:terraceCells[terrace]) {
                Point c=centre(i);
                float t=std::clamp(((c.x-a.x)*ex+(c.y-a.y)*ey)/l2,0.0f,1.0f),d=std::hypot(c.x-(a.x+ex*t),c.y-(a.y+ey*t));
                if(d<radius)out.push_back(i);
                if(d<bestD) {bestD=d;best=i;}
            }
            if(out.empty()&&!terraceCells[terrace].empty())out.push_back(best);
            return out;
        };
        auto lineEnds=[&](int line,Point &a,Point &b) {
            a={units(lines[line].v1->x),units(lines[line].v1->y)};b={units(lines[line].v2->x),units(lines[line].v2->y)};
        };
        for(size_t t=0;t<terraces.size();++t) {
            const Terrace &terrace=terraces[t];
            const auto &cells=terraceCells[t];
            if(cells.empty())continue;
            float in=0,out=0;
            if(terrace.in.empty()&&!terrace.out.empty()) {spread(cells,terrace.supply);in+=terrace.supply;}
            for(int e:terrace.in) {Point a,b;lineEnds(spills[e].line,a,b);spread(along((int)t,a,b,cell*1.5f),spills[e].discharge);in+=spills[e].discharge;}
            for(int e:terrace.out) {Point a,b;lineEnds(spills[e].line,a,b);spread(along((int)t,a,b,cell*1.5f),-spills[e].discharge);out+=spills[e].discharge;}
            for(const auto &l:terrace.landings) {spread(along((int)t,l.first,l.first,24),l.second);in+=l.second;}
            for(const auto &d:terrace.drains) {spread(along((int)t,d.first,d.first,24),-d.second);out+=d.second;}
            if(std::abs(in-out)>1e-4f)spread(cells,out-in);   // what stays: taken in all over (a pool it can't leave)
        }
        // Over-relaxed in place over the wet cells alone, each with the neighbours of its own
        // terrace found once.
        std::vector<uint32_t> wetCells;
        std::vector<std::array<int32_t,4>> joined;
        auto same=[&](size_t i,size_t j){return owner[j]>=0&&terraceOf[owner[j]]==terraceOf[owner[i]];};
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            size_t i=(size_t)y*w+x;
            if(owner[i]<0)continue;
            std::array<int32_t,4> n={-1,-1,-1,-1};
            if(x+1<w&&same(i,i+1))n[0]=int32_t(i+1);
            if(x>0&&same(i,i-1))n[1]=int32_t(i-1);
            if(y+1<h&&same(i,i+w))n[2]=int32_t(i+w);
            if(y>0&&same(i,i-w))n[3]=int32_t(i-w);
            wetCells.push_back(uint32_t(i));joined.push_back(n);
        }
        // A checkerboard: the even cells, then the odd, so no cell waits on the one just before it.
        std::vector<uint32_t> order(wetCells.size());
        std::vector<float> share(wetCells.size(),0);
        {
            size_t even=0;
            for(size_t k=0;k<wetCells.size();++k)if((wetCells[k]%w+wetCells[k]/w)%2==0)order[even++]=uint32_t(k);
            for(size_t k=0,odd=even;k<wetCells.size();++k)if((wetCells[k]%w+wetCells[k]/w)%2!=0)order[odd++]=uint32_t(k);
            for(size_t k=0;k<wetCells.size();++k) {int c=0;for(int32_t j:joined[k])c+=j>=0;share[k]=c?1.0f/c:0.0f;}
        }
        for(int pass=0;pass<250;++pass)
            for(uint32_t k:order) {
                if(share[k]==0)continue;
                const auto &n=joined[k];
                float sum=(n[0]>=0?phi[n[0]]:0)+(n[1]>=0?phi[n[1]]:0)+(n[2]>=0?phi[n[2]]:0)+(n[3]>=0?phi[n[3]]:0);
                size_t i=wetCells[k];
                phi[i]+=1.9f*((sum+source[i])*share[k]-phi[i]);
            }
        // The water runs down the potential; each body's middling speed (the upper quartile of its
        // inferred cells) is held at 0.8 texels a tic, none above 1.5.
        std::vector<Point> stream(owner.size(),Point{0,0});
        std::vector<std::vector<float>> speeds(bodies.size());
        for(size_t k=0;k<wetCells.size();++k) {
            size_t i=wetCells[k];const auto &n=joined[k];
            float gx=n[0]>=0&&n[1]>=0?(phi[n[0]]-phi[n[1]])/2:n[0]>=0?phi[n[0]]-phi[i]:n[1]>=0?phi[i]-phi[n[1]]:0;
            float gy=n[2]>=0&&n[3]>=0?(phi[n[2]]-phi[n[3]])/2:n[2]>=0?phi[n[2]]-phi[i]:n[3]>=0?phi[i]-phi[n[3]]:0;
            stream[i]={-gx,-gy};
            if(!currents[owner[i]].authored)speeds[bodyOf[owner[i]]].push_back(std::hypot(gx,gy));
        }
        std::vector<float> scale(bodies.size(),0);
        for(size_t b=0;b<bodies.size();++b) {
            auto &s=speeds[b];
            if(s.empty())continue;
            std::nth_element(s.begin(),s.begin()+s.size()*3/4,s.end());
            float q=s[s.size()*3/4];
            if(q>1e-9f)scale[b]=0.8f/q;
        }
        for(size_t i:wetCells) {
            if(currents[owner[i]].authored)continue;
            Point v={stream[i].x*scale[bodyOf[owner[i]]],stream[i].y*scale[bodyOf[owner[i]]]};
            float m=std::hypot(v.x,v.y);
            if(m>1.5f) {v.x*=1.5f/m;v.y*=1.5f/m;}
            base[i]=v;
        }
    }
    // Over a lip water runs straight across the edge: near every spill, on the step above and
    // in the water below, the flow turns square to the lip, downhill, held firmly at the edge and
    // easing back into the rest of the flow over reach units.
    constexpr float reach=40;
    std::vector<float> lipShare(owner.size(),0);
    for(const Spill &e:spills) {
        const line_t &line=lines[e.line];
        const vertex_t *va=e.side?line.v2:line.v1,*vb=e.side?line.v1:line.v2;
        float ax=units(va->x),ay=units(va->y),bx=units(vb->x),by=units(vb->y),ex=bx-ax,ey=by-ay,l=std::hypot(ex,ey);
        if(l<1)continue;
        float nx=ey/l,ny=-ex/l;   // into the lower side
        int body=terraces[e.to].body;
        int x0=std::max(0,int((std::min(ax,bx)-reach-minx)/cell)),x1=std::min(w-1,int((std::max(ax,bx)+reach-minx)/cell));
        int y0=std::max(0,int((std::min(ay,by)-reach-miny)/cell)),y1=std::min(h-1,int((std::max(ay,by)+reach-miny)/cell));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
            size_t i=(size_t)y*w+x;
            if(owner[i]<0||bodyOf[owner[i]]!=body)continue;
            float cx=minx+(x+0.5f)*cell,cy=miny+(y+0.5f)*cell;
            float t=std::clamp(((cx-ax)*ex+(cy-ay)*ey)/(l*l),0.0f,1.0f);
            float d=std::hypot(cx-(ax+ex*t),cy-(ay+ey*t));
            if(d>=reach)continue;
            float share=1-d/reach;share*=share;
            if(share<=lipShare[i])continue;
            lipShare[i]=share;
            float speed=std::max(currents[owner[i]].speed,0.75f);
            // Spilling: on the step above, the water speeds up into the edge, to the speed it
            // slides down the face at, so the motion carries on over the lip without a stop.
            if(terraceOf[owner[i]]==e.from)speed+=(std::max(1.5f,speed)-speed)*share;
            Point own=currents[owner[i]].authored?Point{rawDirection[owner[i]].x*currents[owner[i]].speed,rawDirection[owner[i]].y*currents[owner[i]].speed}:base[i];
            float hold=currents[owner[i]].authored?0.6f:1.0f;   // the game's own current keeps a say
            base[i]={own.x+(nx*speed-own.x)*share*hold,own.y+(ny*speed-own.y)*share*hold};
            pin[i]=std::max(pin[i],0.8f*share);
        }
    }
    flow=base;
    static const int step[4][2]={{1,0},{-1,0},{0,1},{0,-1}};
    std::vector<Point> next(flow.size());
    // Each wet cell's neighbours for the smoothing (upstream and level only) and its banks,
    // found once.
    struct Smooth { uint32_t cell; int32_t from[4]; uint8_t banks; };
    std::vector<Smooth> smooth;
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        size_t i=(size_t)y*w+x;
        if(owner[i]<0)continue;
        Smooth m{uint32_t(i),{-1,-1,-1,-1},0};
        for(int k=0;k<4;++k) {
            int nx=x+step[k][0],ny=y+step[k][1];
            bool inside=nx>=0&&ny>=0&&nx<w&&ny<h;
            size_t j=inside?(size_t)ny*w+nx:0;
            bool ours=inside&&owner[j]>=0&&bodyOf[owner[j]]==bodyOf[owner[i]];
            if(ours&&height[j]>=height[i]-0.5f)m.from[k]=int32_t(j);   // upstream and level only
            if(!ours||height[j]>height[i]+0.5f)m.banks|=uint8_t(1<<k);   // along a bank, never into it
        }
        smooth.push_back(m);
    }
    for(int pass=0;pass<80;++pass) {
        for(const Smooth &m:smooth) {
            size_t i=m.cell;
            float sx=flow[i].x,sy=flow[i].y,n=1;
            for(int32_t j:m.from)if(j>=0) {sx+=flow[j].x;sy+=flow[j].y;++n;}
            Point v={sx/n+(base[i].x-sx/n)*pin[i],sy/n+(base[i].y-sy/n)*pin[i]};
            for(int k=0;k<4;++k) {
                if(!(m.banks&(1<<k)))continue;
                float into=v.x*step[k][0]+v.y*step[k][1];
                if(into>0) {v.x-=into*step[k][0];v.y-=into*step[k][1];}
            }
            next[i]=v;
        }
        for(const Smooth &m:smooth)flow[m.cell]=next[m.cell];
    }
    // Calm along the banks: the water slows toward a bank (dry ground, another body, a higher
    // step) to nearly still at the edge over calmReach units, so a big pool moves in its middle
    // and lies quiet along its sides. The game's own currents keep at least half their speed.
    {
        constexpr float calmReach=48;
        std::vector<float> toBank(owner.size(),1e9f);
        auto bankBeside=[&](int x,int y) {
            size_t i=(size_t)y*w+x;
            for(const auto &d:step) {
                int nx=x+d[0],ny=y+d[1];
                if(nx<0||ny<0||nx>=w||ny>=h)return true;
                size_t j=(size_t)ny*w+nx;
                if(owner[j]<0||bodyOf[owner[j]]!=bodyOf[owner[i]])return true;   // a higher step of the body pours in: no bank
            }
            return false;
        };
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {size_t i=(size_t)y*w+x;if(owner[i]>=0&&bankBeside(x,y))toBank[i]=cell*0.5f;}
        // Two sweeps of a chamfer distance over the wet cells.
        const float diagonal=cell*1.41421356f;
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            size_t i=(size_t)y*w+x;if(owner[i]<0)continue;
            if(x>0&&owner[i-1]>=0)toBank[i]=std::min(toBank[i],toBank[i-1]+cell);
            if(y>0&&owner[i-w]>=0)toBank[i]=std::min(toBank[i],toBank[i-w]+cell);
            if(x>0&&y>0&&owner[i-w-1]>=0)toBank[i]=std::min(toBank[i],toBank[i-w-1]+diagonal);
            if(x+1<w&&y>0&&owner[i-w+1]>=0)toBank[i]=std::min(toBank[i],toBank[i-w+1]+diagonal);
        }
        for(int y=h-1;y>=0;--y)for(int x=w-1;x>=0;--x) {
            size_t i=(size_t)y*w+x;if(owner[i]<0)continue;
            if(x+1<w&&owner[i+1]>=0)toBank[i]=std::min(toBank[i],toBank[i+1]+cell);
            if(y+1<h&&owner[i+w]>=0)toBank[i]=std::min(toBank[i],toBank[i+w]+cell);
            if(x+1<w&&y+1<h&&owner[i+w+1]>=0)toBank[i]=std::min(toBank[i],toBank[i+w+1]+diagonal);
            if(x>0&&y+1<h&&owner[i+w-1]>=0)toBank[i]=std::min(toBank[i],toBank[i+w-1]+diagonal);
        }
        for(size_t i=0;i<owner.size();++i) {
            if(owner[i]<0)continue;
            float t=std::clamp(toBank[i]/calmReach,0.0f,1.0f),calm=0.1f+0.9f*t*t*(3-2*t);
            if(currents[owner[i]].authored)calm=1;   // the game's currents run bank to bank, as the game draws them
            flow[i].x*=calm;flow[i].y*=calm;
        }
    }
    // Churn where falling water lands: the water it hits is broken up and foams, more for a taller,
    // better-fed fall (its strength, as the mist plumes take it), out to 24-96 units from the
    // foot by the drop, fading with the square of the distance. The shader turns it into foam
    // flecks that boil at the plunge and drift off with the water (world/flow.glsl).
    std::vector<float> churn(owner.size(),0);
    for(const WaterLanding &l:landings) {
        // Every step onto water breaks it at least a little: a short step between strips of a
        // river churns a narrow band just below it (on Raven's bright streaked flowing water the
        // weaker churn of a 16-unit step didn't show).
        float strength=std::clamp(1.2f*l.drop/128*std::clamp(std::sqrt(waterLandingWater(l.line,l.side)),0.6f,1.5f),0.4f,1.0f);
        float reachOut=std::clamp(24+l.drop*0.5f,24.0f,96.0f);
        float ex=l.b.x-l.a.x,ey=l.b.y-l.a.y,l2=std::max(ex*ex+ey*ey,1e-6f);
        int x0=std::max(0,int((std::min(l.a.x,l.b.x)-reachOut-minx)/cell)),x1=std::min(w-1,int((std::max(l.a.x,l.b.x)+reachOut-minx)/cell));
        int y0=std::max(0,int((std::min(l.a.y,l.b.y)-reachOut-miny)/cell)),y1=std::min(h-1,int((std::max(l.a.y,l.b.y)+reachOut-miny)/cell));
        for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
            size_t i=(size_t)y*w+x;
            if(owner[i]!=l.sector&&(owner[i]<0||terraceOf[owner[i]]!=terraceOf[l.sector]))continue;
            float cx=minx+(x+0.5f)*cell,cy=miny+(y+0.5f)*cell;
            if((cx-l.a.x)*l.n.x+(cy-l.a.y)*l.n.y<-cell)continue;   // in front of the fall, not behind it
            float t=std::clamp(((cx-l.a.x)*ex+(cy-l.a.y)*ey)/l2,0.0f,1.0f),d=std::hypot(cx-(l.a.x+ex*t),cy-(l.a.y+ey*t));
            if(d>=reachOut)continue;
            float k=1-d/reachOut;
            churn[i]=std::max(churn[i],strength*k*k);
        }
    }
    // The flow at a point: the wet cells round it, weighted by nearness; and its churn.
    auto flowAt=[&](float px,float py,Point &v,float &ch) {
        ch=0;
        float gx=(px-minx)/cell-0.5f,gy=(py-miny)/cell-0.5f;
        int x0=(int)std::floor(gx),y0=(int)std::floor(gy);
        float fx=gx-x0,fy=gy-y0,total=0;v={0,0};
        for(int k=0;k<4;++k) {
            int x=x0+(k&1),y=y0+(k>>1);
            if(x<0||y<0||x>=w||y>=h)continue;
            size_t i=(size_t)y*w+x;
            if(owner[i]<0)continue;
            float wgt=((k&1)?fx:1-fx)*((k>>1)?fy:1-fy)+1e-4f;
            v.x+=flow[i].x*wgt;v.y+=flow[i].y*wgt;ch+=churn[i]*wgt;total+=wgt;
        }
        if(total>0) {v.x/=total;v.y/=total;ch/=total;}
        return total>0;
    };
    // Each floor of moving water cut on the grid, its corners carrying the flow in the flat's own
    // frame (turned with its sector's current, as the scroll turns it).
    for(int leaf=0;leaf<numsubsectors;++leaf) {
        int s=int(subsectors[leaf].sector-sectors);
        if(currents[s].speed<=0)continue;
        const auto &poly=floors[leaf];
        if(poly.size()<3)continue;
        const Current &c=currents[s];
        const auto &b=floorBounds[leaf];
        std::vector<FlowVertex> &out=leafFlow[leaf];
        // Grid lines from whole cell numbers, the same floats in every leaf (stepped from each
        // leaf's own corner they drifted apart, another source of the cracks).
        auto gridX=[&](int k){return snapCut(minx+k*cell);};
        auto gridY=[&](int k){return snapCut(miny+k*cell);};
        int kx0=(int)std::floor((b[0]-minx)/cell),kx1=(int)std::floor((b[2]-minx)/cell);
        int ky0=(int)std::floor((b[1]-miny)/cell),ky1=(int)std::floor((b[3]-miny)/cell);
        for(int kx=kx0;kx<=kx1;++kx) {
            std::vector<Point> column=clipAxis(clipAxis(poly,0,gridX(kx),true),0,gridX(kx+1),false);
            if(column.size()<3)continue;
            for(int ky=ky0;ky<=ky1;++ky) {
                std::vector<Point> piece=clipAxis(clipAxis(column,1,gridY(ky),true),1,gridY(ky+1),false);
                if(piece.size()<3)continue;
                std::vector<FlowVertex> corners;
                for(Point p:piece) {
                    Point v;float ch;
                    if(!flowAt(p.x,p.y,v,ch))v={rawDirection[s].x*c.speed,rawDirection[s].y*c.speed};
                    corners.push_back({p.x,p.y,v.x*c.dx+v.y*c.dy,v.x*c.dy-v.y*c.dx,ch});
                }
                for(size_t n=1;n+1<corners.size();++n)out.insert(out.end(),{corners[0],corners[n],corners[n+1]});
            }
        }
    }
}
}

void findWaterFlow() {
    bodies.clear();terraces.clear();spills.clear();landings.clear();landingOfSide.assign(2*(size_t)numlines,-1);
    bodyOf.assign(numsectors,-1);terraceOf.assign(numsectors,-1);
    currents.assign(numsectors,Current{});
    fallSpeed.assign(2*(size_t)numlines,0);
    wasFlowing.resize(numsectors);wasReflective.resize(numsectors);
    for(int s=0;s<numsectors&&s<(int)sectorMist.size();++s) {wasFlowing[s]=sectorMist[s].flowing;wasReflective[s]=sectorMist[s].reflective;}
    appliedFlow=-1;
    const bool log=M_CheckParm((char*)"-waterflowlog")>0;
    std::vector<std::string> moves=waterMovers();
    auto liquid=[&](const sector_t *s) {return s&&(size_t)(s-sectors)<sectorMist.size()&&sectorMist[s-sectors].liquid&&s->floorpic!=skyflatnum;};
    std::vector<int> family(numsectors,-1);
    for(int s=0;s<numsectors;++s)if(liquid(&sectors[s]))family[s]=liquidFamily(sectors[s]);

    // Bodies: liquid floors of one kind joined across open lines; terraces: those at one height.
    std::vector<int> bodyRoot(numsectors),terraceRoot(numsectors);
    for(int s=0;s<numsectors;++s)bodyRoot[s]=terraceRoot[s]=s;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        if(!line.frontsector||!line.backsector||line.frontsector==line.backsector)continue;
        int a=int(line.frontsector-sectors),b=int(line.backsector-sectors);
        if(family[a]<0||family[a]!=family[b])continue;
        bodyRoot[findRoot(bodyRoot,a)]=findRoot(bodyRoot,b);
        if(line.frontsector->floorheight==line.backsector->floorheight)terraceRoot[findRoot(terraceRoot,a)]=findRoot(terraceRoot,b);
    }
    std::vector<int> bodyIndex(numsectors,-1),terraceIndex(numsectors,-1);
    for(int s=0;s<numsectors;++s) {
        if(family[s]<0)continue;
        int r=findRoot(bodyRoot,s);
        if(bodyIndex[r]<0) {bodyIndex[r]=(int)bodies.size();bodies.push_back({});bodies.back().family=family[s];}
        bodyOf[s]=bodyIndex[r];bodies[bodyOf[s]].sectors.push_back(s);
        int t=findRoot(terraceRoot,s);
        if(terraceIndex[t]<0) {terraceIndex[t]=(int)terraces.size();terraces.push_back({});terraces.back().body=bodyOf[s];terraces.back().floor=units(sectors[s].floorheight);++bodies[bodyOf[s]].terraces;}
        terraceOf[s]=terraceIndex[t];terraces[terraceOf[s]].sectors.push_back(s);
    }
    // Each terrace's area and middle, from the floor polygons drawn.
    std::vector<float> sectorArea(numsectors,0);std::vector<Point> sectorMiddle(numsectors,Point{0,0});
    for(int s=0;s<numsectors;++s) {
        if(family[s]<0||s>=(int)sectorFloors.size())continue;
        double area=0,mx=0,my=0;
        for(int leaf:sectorFloors[s]) {
            const auto &poly=floors[leaf];
            for(size_t n=1;n+1<poly.size();++n) {
                double a=std::abs((poly[n].x-poly[0].x)*(poly[n+1].y-poly[0].y)-(poly[n+1].x-poly[0].x)*(poly[n].y-poly[0].y))/2;
                area+=a;mx+=a*(poly[0].x+poly[n].x+poly[n+1].x)/3;my+=a*(poly[0].y+poly[n].y+poly[n+1].y)/3;
            }
        }
        sectorArea[s]=(float)area;
        if(area>0)sectorMiddle[s]={float(mx/area),float(my/area)};
        Terrace &t=terraces[terraceOf[s]];
        t.middle.x+=sectorMiddle[s].x*(float)area;t.middle.y+=sectorMiddle[s].y*(float)area;t.area+=(float)area;
    }
    for(Terrace &t:terraces)if(t.area>0) {t.middle.x/=t.area;t.middle.y/=t.area;}

    // Spills down the steps inside a body, painted or not; falls feeding a body or draining it.
    std::vector<float> fed(terraces.size(),0),drained(terraces.size(),0);
    struct WallFall { int line,side; float water,drop; };
    std::vector<WallFall> wallFalls;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        float length=std::hypot(units(line.v2->x-line.v1->x),units(line.v2->y-line.v1->y));
        Point middle={units(line.v1->x+line.v2->x)/2,units(line.v1->y+line.v2->y)/2};
        for(int side=0;side<2;++side) {
            if(line.sidenum[side]<0)continue;
            const sector_t *here=sides[line.sidenum[side]].sector,*other=side?line.frontsector:line.backsector;
            int h=int(here-sectors),o=other?int(other-sectors):-1;
            bool painted=fallTexture(line,side)!=0;
            bool still=!moves[h].empty()||(o>=0&&!moves[o].empty());
            float drop=other?units(other->floorheight-here->floorheight):units(here->ceilingheight-here->floorheight);
            // Falling water slides down its wall, the faster the taller the fall (0.75-2 texels a tic;
            // 1.5-4 looked sped up).
            if(painted&&!still&&drop>0)fallSpeed[(size_t)i*2+side]=std::clamp(0.75f+drop/128,0.75f,2.0f);
            if(family[h]<0) {
                // Water pouring off a liquid floor onto dry ground drains its terrace.
                if(painted&&o>=0&&family[o]>=0&&drop>0&&!still) {
                    drained[terraceOf[o]]+=length/widthUnit;++bodies[bodyOf[o]].sinks;
                    terraces[terraceOf[o]].drains.push_back({middle,length/widthUnit});
                }
                continue;
            }
            if(!other) {   // falling from the ceiling into the water
                if(painted) {fed[terraceOf[h]]+=length/widthUnit;++bodies[bodyOf[h]].sources;terraces[terraceOf[h]].landings.push_back({middle,length/widthUnit});wallFalls.push_back({i,side,length/widthUnit,drop});}
                continue;
            }
            if(drop<=0)continue;
            if(family[o]!=family[h]) {   // a fall from a dry ledge (or another liquid) feeds this water
                if(painted&&!still) {fed[terraceOf[h]]+=length/widthUnit;++bodies[bodyOf[h]].sources;terraces[terraceOf[h]].landings.push_back({middle,length/widthUnit});wallFalls.push_back({i,side,length/widthUnit,drop});}
                continue;
            }
            if(still) {++bodies[bodyOf[h]].movers;continue;}
            int from=terraceOf[o],to=terraceOf[h];
            if(from==to)continue;
            spills.push_back({i,side,from,to,length,drop,0,painted,middle});
            terraces[from].out.push_back((int)spills.size()-1);
            terraces[to].in.push_back((int)spills.size()-1);
        }
    }
    // The game's currents.
    for(int s=0;s<numsectors;++s)if(family[s]>=0&&authoredCurrent(s,currents[s]))++bodies[bodyOf[s]].authored;
    for(Body &b:bodies)b.moving=b.sources||b.sinks||b.authored||std::any_of(b.sectors.begin(),b.sectors.end(),[&](int s){return !terraces[terraceOf[s]].out.empty()||!terraces[terraceOf[s]].in.empty();});

    // How much water passes: from the top down, each terrace passes on what reaches it and what
    // falls into it; a terrace nothing reaches is a headwater, as wide as the edges it spills
    // over; what leaves is shared by the spills' widths.
    std::vector<int> order(terraces.size());
    for(size_t n=0;n<order.size();++n)order[n]=(int)n;
    std::sort(order.begin(),order.end(),[&](int a,int b){return terraces[a].floor>terraces[b].floor;});
    for(int t:order) {
        Terrace &terrace=terraces[t];
        float in=fed[t];
        for(int e:terrace.in)in+=spills[e].discharge;
        float outWidth=0;
        for(int e:terrace.out)outWidth+=spills[e].length;
        if(terrace.in.empty()&&outWidth>0)in+=outWidth/widthUnit;
        terrace.supply=in;
        for(int e:terrace.out)spills[e].discharge=in*spills[e].length/outWidth;
    }

    // Each current's own direction, before the flat's turn to an eighth (the grid's start).
    std::vector<Point> rawDirection(numsectors,Point{1,0});
    // Currents where the game gave none: each floor of a moving terrace heads for the edges its
    // water leaves by and away from where water lands in it, weighted by the water and by
    // nearness. As fast as the water through the terrace for its size (0.25-1.5 texels a tic),
    // the slower the more the pulls cancel (a pool fed from all round barely drifts).
    for(int s=0;s<numsectors;++s) {
        if(family[s]<0||currents[s].authored||!bodies[bodyOf[s]].moving)continue;
        const Terrace &t=terraces[terraceOf[s]];
        if(t.supply<=0&&drained[terraceOf[s]]<=0)continue;
        Point c=sectorMiddle[s];
        float vx=0,vy=0,total=0;
        auto pull=[&](Point toward,float water,float sign) {
            float dx=toward.x-c.x,dy=toward.y-c.y,d=std::hypot(dx,dy);
            if(d<1)return;
            float w=water/(1+d/256);
            vx+=sign*dx/d*w;vy+=sign*dy/d*w;total+=w;
        };
        for(int e:t.out)pull(spills[e].middle,spills[e].discharge,1);
        for(int e:t.in)pull(spills[e].middle,spills[e].discharge,-0.6f);
        for(const auto &l:t.landings)pull(l.first,l.second,-0.6f);
        for(const auto &d:t.drains)pull(d.first,d.second,1);
        float length=std::hypot(vx,vy);
        if(total<=0||length<1e-4f)continue;
        float coherence=length/total;
        float through=t.supply/std::max(1.0f,std::sqrt(t.area)/widthUnit);
        float speed=std::clamp(0.25f+coherence*std::min(through,1.0f)*1.25f,0.25f,1.5f);
        Current &cur=currents[s];
        cur.dx=vx/length;cur.dy=vy/length;rawDirection[s]={cur.dx,cur.dy};eighth(cur.dx,cur.dy);
        cur.speed=coherence<0.15f?0.25f:speed;
        ++bodies[bodyOf[s]].inferred;
    }

    // Where falling water lands in a body: every spill's foot and every fall from a wall or ledge,
    // with the water it brings (waterfall foam, the mist plumes in water_mist.cpp).
    auto land=[&](int line,int side,float water,float drop) {
        WaterLanding l{line,side};
        const line_t &ln=lines[line];
        l.a={units((side?ln.v2:ln.v1)->x),units((side?ln.v2:ln.v1)->y)};
        l.b={units((side?ln.v1:ln.v2)->x),units((side?ln.v1:ln.v2)->y)};
        l.length=std::hypot(l.b.x-l.a.x,l.b.y-l.a.y);
        if(l.length<1)return;
        l.n={(l.b.y-l.a.y)/l.length,-(l.b.x-l.a.x)/l.length};
        const sector_t *here=sides[ln.sidenum[side]].sector;
        l.sector=int(here-sectors);l.bottom=units(here->floorheight);l.top=units(here->ceilingheight);
        l.drop=drop;l.water=water;
        float mx=(l.a.x+l.b.x)/2+l.n.x*8,my=(l.a.y+l.b.y)/2+l.n.y*8;
        l.leaf=int(R_PointInSubsector((fixed_t)(mx*FRACUNIT),(fixed_t)(my*FRACUNIT))-subsectors);
        landingOfSide[(size_t)line*2+side]=(int)landings.size();
        landings.push_back(l);
    };
    for(const Spill &e:spills)land(e.line,e.side,e.discharge,e.drop);
    for(const WallFall &f:wallFalls)land(f.line,f.side,f.water,f.drop);
    {
        double sum=0;
        for(const WaterLanding &l:landings)sum+=l.water*widthUnit/std::max(1.0f,l.length);
        landingTypical=landings.empty()?1.0f:std::max(1e-4f,float(sum/landings.size()));
    }
    for(int s=0;s<numsectors;++s)if(currents[s].authored)rawDirection[s]={currents[s].dx,currents[s].dy};
    auto gridStart=std::chrono::steady_clock::now();
    buildFlowGrid(rawDirection);
    double gridMs=std::chrono::duration<double,std::milli>(std::chrono::steady_clock::now()-gridStart).count();
    if(!log)return;
    fprintf(stderr,"waterflow: grid %d wet cells in %.1f ms\n",flowCells,gridMs);
    static const char *kinds[]={"?","?","water","hot water","thick","lava"};
    for(size_t b=0;b<bodies.size();++b) {
        const Body &body=bodies[b];
        float low=1e9f,high=-1e9f;
        for(int s:body.sectors) {low=std::min(low,units(sectors[s].floorheight));high=std::max(high,units(sectors[s].floorheight));}
        int painted=0,bare=0;
        for(const Spill &e:spills)if(terraces[e.from].body==(int)b)(e.painted?painted:bare)++;
        fprintf(stderr,"waterflow: body %zu %s: %zu sectors, %d terraces (%.0f..%.0f), spills %d painted %d bare, %d falls in, %d out, %d skipped (moving), currents %d authored %d inferred: %s\n",
                b,kinds[std::clamp(body.family,0,5)],body.sectors.size(),body.terraces,low,high,painted,bare,body.sources,body.sinks,body.movers,body.authored,body.inferred,body.moving?"moving":"standing");
    }
    for(int s=0;s<numsectors;++s) {
        const Current &c=currents[s];
        if(c.speed<=0||c.authored)continue;
        const Terrace &t=terraces[terraceOf[s]];
        fprintf(stderr,"waterflow: sector %d (terrace at %.0f, %zu in, %zu out, water %.2f) current (%.2f,%.2f) %.2f texels/tic\n",
                s,t.floor,t.in.size(),t.out.size(),t.supply,c.dx,c.dy,c.speed);
    }
    for(const Spill &e:spills)
        fprintf(stderr,"waterflow: spill line %d side %d sector %d -> %d drop %.0f width %.0f %s water %.2f\n",
                e.line,e.side,terraces[e.from].sectors[0],terraces[e.to].sectors[0],e.drop,e.length,e.painted?"painted":"bare",e.discharge);
}

// The current on a floor this tic: the game's own or, with flowing water on, the one inferred
// here; its direction and how far the flat has moved, in whole texels.
bool waterCurrent(int sector,int tic,float &dx,float &dy,float &moved) {
    if(sector<0||(size_t)sector>=currents.size())return false;
    const Current &c=currents[sector];
    if(c.speed<=0||(!c.authored&&!settings.waterFlow))return false;
    if(c.authored&&!settings.waterFlow) {   // as the game draws it
        int turns,step;
        if(!Game_FlatScroll(sector,tic,&turns,&step))return false;
        static const float flow[4][2]={{1,0},{0,1},{-1,0},{0,-1}};
        dx=flow[turns&3][0];dy=flow[turns&3][1];moved=(float)step;
        return true;
    }
    dx=c.dx;dy=c.dy;
    moved=std::fmod(std::floor(tic*c.speed*drawnSpeed),64.0f);
    return true;
}

// How far down a wall of falling water has slid this tic, in whole texels (0: not falling).
float waterFallSlide(int line,int side,int tic) {
    if(!settings.waterFlow||fallSpeed.empty()||line<0||line>=numlines)return 0;
    float speed=fallSpeed[(size_t)line*2+side];
    return speed>0?std::floor(tic*speed):0;
}

// The flags the flow changes, kept in step with the option: an inferred current carries its
// floor as the game's own do, and the banks hold no drawn ripples against it. Per sector, the
// floor takes the sheen instead of the mirror; Smooth, where each pixel knows how fast its water
// runs, a pool keeps its mirror and the shader breaks it only where the water moves (world.frag).
// The game's own currents never mirror (its rivers).
void applyWaterFlow() {
    if(currents.empty()||appliedFlow==settings.waterFlow)return;
    appliedFlow=settings.waterFlow;
    for(int s=0;s<numsectors&&s<(int)sectorMist.size()&&s<(int)wasFlowing.size();++s) {
        bool inferred=settings.waterFlow&&currents[s].speed>0&&!currents[s].authored;
        sectorMist[s].flowing=wasFlowing[s]||inferred;
        sectorMist[s].reflective=wasReflective[s]&&(!inferred||settings.waterFlow>=2);
    }
}

// Which eighth a direction is, east 0, counterclockwise (for the shader: vTint.b -3 less it).
static float eighthOf(float dx,float dy) {
    int k=(int)std::lround(std::atan2(dy,dx)/(doomPi/4));
    return float(((k%8)+8)%8);
}
// A water's own steady current (the game's, or the one inferred, with flowing water on), map
// units a tic: for the shore ripples (liquids.cpp). False where it has none.
bool waterSteadyCurrent(int sector,float &vx,float &vy) {
    vx=vy=0;
    if(sector<0||(size_t)sector>=currents.size())return false;
    const Current &c=currents[sector];
    if(c.speed<=0||(!c.authored&&!settings.waterFlow))return false;
    vx=c.dx*c.speed*drawnSpeed;vy=c.dy*c.speed*drawnSpeed;
    return true;
}
// A floor of moving water drawn on the flow grid: its pieces carry the flow (vSun, texels a tic in
// the flat's own frame) and its sector's steady current (red, negated), flagged for the shader
// (blue -3, less the eighth its flat is turned to: world/flow.glsl); water also takes the sheen
// (green -1, less the churn). False where the leaf has none, or flowing water isn't Smooth.
bool addFlowingFloor(std::vector<Vertex> &out,int leaf,float z,float light,unsigned mode,bool water) {
    if(settings.waterFlow<2||leaf<0||(size_t)leaf>=leafFlow.size()||leafFlow[leaf].empty())return false;
    const Current &c=currents[subsectors[leaf].sector-sectors];
    for(const FlowVertex &f:leafFlow[leaf]) {
        Vertex v{f.x,f.y,z,f.x*c.dx+f.y*c.dy,f.x*c.dy-f.y*c.dx,light,mode};
        // red: minus the sector's own steady current along the flat's east (scrolled endlessly);
        // green: water's sheen flag (-1) less its churn.
        v.red=-c.speed*drawnSpeed;v.green=water?-1.0f-f.churn:0.0f;v.blue=-3.0f-eighthOf(c.dx,c.dy);v.sunU=f.fu*drawnSpeed;v.sunV=f.fv*drawnSpeed;
        out.push_back(v);
    }
    return true;
}

const std::vector<WaterLanding> &waterLandings() {return landings;}
// The water a fall brings for each 64 units of its foot, against the level's typical landing (1),
// 0 where the network knows no landing there.
float waterLandingWater(int line,int side) {
    if(line<0||line>=numlines||landingOfSide.empty())return 0;
    int k=landingOfSide[(size_t)line*2+side];
    return k<0?0:landings[k].water*widthUnit/std::max(1.0f,landings[k].length)/landingTypical;
}
}
