/* Water lips (PLAN-water-lips.md, settings.waterfallLips): the top edge of a step of
   falling water, where flowing water on a higher floor pours over onto a lower one.
   Real water leaves the edge in a curve and falls a little clear of the rock, so
   each lip gets a sheet: from the old tip, tangent to the upper floor, a quarter
   circle of the radius down to a curtain standing that far in front of the riser,
   down to the lower floor. Everything lies outside the step, so nothing is cut and
   the map, collision and the classic renderer keep their square steps; things wade
   through the sheet, which is water.
   Found once a level from the WAD's lines; the shapes are cached and rebuilt only
   when the radius changes. With -waterlipslog every side of falling water is listed
   with the reason it gets a lip or stays square. */
#include "internal.h"
extern "C" {
void R_TextureName(int texture,char *name);
}

namespace doom3d {
namespace {
// Quarter-circle segments: each under a texel at the radii offered.
constexpr int arcSegments=4;
// Lower than this the riser is a ripple, not a fall.
constexpr float lowestDrop=8;

// One cross-section of the sheet: its two ends in plan, its height, and how far down
// the sheet it lies from the tip (the texture runs down the unrolled profile).
struct Ring { Point a,b; float z,down; };
// How an end of the sheet finishes: on a neighbouring lip's mitre, clipped against a
// taller neighbour, square and open (a cap closes the gap behind the curtain).
enum class End { Mitre,Clip,Open };
// A lip: the side the water falls down (its lower section), sector the lower step,
// upper the step the water pours from. a, b as the wall is drawn (wallGeometry), the
// lower step on the right; n the unit normal into it; top, bottom the riser's.
struct Lip {
    int line,side,sector,upper;
    Point a,b,n;float length,top,bottom,drop;
    End ends[2];Point toward[2];   // per end: how it finishes, and the neighbour's normal (mitre) or line (clip)
    float radius;std::vector<Ring> rings;
};
std::vector<Lip> lips;
std::vector<int> lipOfSide;   // line*2+side: index into lips, -1
int builtRadius=-1;

bool liquidFloor(const sector_t &sector) {
    char name[9];memcpy(name,lumpinfo[firstflat+sector.floorpic].name,8);name[8]=0;int next;
    return Game_LiquidFlat(name)!=GAME_LIQUID_NONE&&P_PicAnimationNext(false,sector.floorpic,&next)>0;
}
// Vanilla's manual doors: the sector behind the line moves, whatever its tag.
bool manualDoor(int special) {
    switch(special){case 1:case 26:case 27:case 28:case 31:case 32:case 33:case 34:case 117:case 118:return true;}
    return false;
}
// Why a sector can move, open or shut now; empty if it never does. Every sector the
// tag of a moving special names (not a teleport's or a light switch's); the sector behind
// a manual door; and the steps a stair builder raises after its tagged sector, walked as
// EV_BuildStairs walks them: across a two-sided line the step fronts, to the back sector
// on the same floor flat.
std::vector<std::string> findMovers() {
    std::vector<std::string> why(numsectors);
    std::vector<int> byTag(65536,-1),stairsByTag(65536,-1);
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        if(line.tag&&Game_SpecialMoves(line.special)) {
            if(byTag[(unsigned short)line.tag]<0)byTag[(unsigned short)line.tag]=i;
            if(Game_StairSpecial(line.special)&&stairsByTag[(unsigned short)line.tag]<0)stairsByTag[(unsigned short)line.tag]=i;
        }
        if(manualDoor(line.special)&&line.backsector) {
            std::string &w=why[line.backsector-sectors];
            if(w.empty())w="manual door, line "+std::to_string(i);
        }
    }
    for(int s=0;s<numsectors;++s) {
        unsigned short tag=(unsigned short)sectors[s].tag;
        if(!tag||byTag[tag]<0)continue;
        if(why[s].empty())why[s]="tag "+std::to_string(tag)+", line "+std::to_string(byTag[tag]);
        if(stairsByTag[tag]<0)continue;
        const sector_t *step=&sectors[s];
        int flat=step->floorpic,count=0;
        std::vector<char> seen(numsectors,0);seen[s]=1;
        for(bool found=true;found;) {
            found=false;
            for(int n=0;n<step->linecount;++n) {
                const line_t &line=*step->lines[n];
                if(!(line.flags&ML_TWOSIDED)||line.frontsector!=step||!line.backsector)continue;
                const sector_t *next=line.backsector;
                int index=int(next-sectors);
                if(next->floorpic!=flat||seen[index])continue;
                seen[index]=1;++count;
                if(why[index].empty())why[index]="stair step "+std::to_string(count)+" from line "+std::to_string(stairsByTag[tag]);
                step=next;found=true;
                break;
            }
        }
    }
    return why;
}
float cross(Point p,Point q) {return p.x*q.y-p.y*q.x;}
float dot(Point p,Point q) {return p.x*q.x+p.y*q.y;}
// A side's ends as wallGeometry draws it, and the normal into its own sector (on the right).
void sideFrame(const line_t &line,int side,Point &a,Point &b,Point &n,float &length) {
    a={units((side?line.v2:line.v1)->x),units((side?line.v2:line.v1)->y)};
    b={units((side?line.v1:line.v2)->x),units((side?line.v1:line.v2)->y)};
    length=std::hypot(b.x-a.x,b.y-a.y);
    n={(b.y-a.y)/length,-(b.x-a.x)/length};
}
// How the lip's end at its vertex (end 0: a, 1: b) finishes. The neighbour is the next
// line round that vertex bounding the lower step, turning from the lip into the step.
void finishEnd(Lip &lip,int end,const std::vector<std::vector<int>> &atVertex) {
    const line_t &line=lines[lip.line];
    const vertex_t *corner=end==0?(lip.side?line.v2:line.v1):(lip.side?line.v1:line.v2);
    Point v=end==0?lip.a:lip.b,e={(end==0?1.0f:-1.0f)*(lip.b.x-lip.a.x)/lip.length,(end==0?1.0f:-1.0f)*(lip.b.y-lip.a.y)/lip.length};
    float turn=cross(e,lip.n)>0?1.0f:-1.0f;
    const sector_t *lower=&sectors[lip.sector];
    int best=-1;float bestAngle=1e9f;Point bestDir{};
    for(int j:atVertex[corner-vertexes]) {
        if(j==lip.line)continue;
        const line_t &other=lines[j];
        bool front=other.frontsector==lower,back=other.backsector==lower;
        if(front==back)continue;   // not on the step's edge (or inside it)
        const vertex_t *far=other.v1==corner?other.v2:other.v1;
        Point c={units(far->x)-v.x,units(far->y)-v.y};
        float l=std::hypot(c.x,c.y);if(l<1e-3f)continue;
        c={c.x/l,c.y/l};
        float angle=turn*std::atan2(cross(e,c),dot(e,c));
        if(angle<=1e-4f)angle+=2*doomPi;
        if(angle<bestAngle) {bestAngle=angle;best=j;bestDir=c;}
    }
    lip.ends[end]=End::Open;
    if(best<0)return;
    const line_t &other=lines[best];
    int lowerSide=other.frontsector==lower?0:1;
    const sector_t *beyond=lowerSide?other.frontsector:other.backsector;
    // Another lip into the same step from the same height: the two sheets meet on a mitre.
    int neighbour=lipOfSide[(size_t)best*2+lowerSide];
    if(neighbour>=0&&lips[neighbour].upper>=0&&sectors[lips[neighbour].upper].floorheight==sectors[lip.upper].floorheight) {
        Point a2,b2,n2;float l2;sideFrame(other,lowerSide,a2,b2,n2,l2);
        if(1+dot(lip.n,n2)>0.5f) {lip.ends[end]=End::Mitre;lip.toward[end]=n2;return;}
    }
    // A wall, or ground at least as high as the lip, standing over the whole profile: the
    // sheet runs into it. Along the same line it simply stops, hidden behind whatever is there.
    bool tall=!beyond||units(beyond->floorheight)>=lip.top||beyond->ceilingheight<=beyond->floorheight;
    if(!tall)return;
    lip.ends[end]=std::abs(cross(e,bestDir))>0.25f?End::Clip:End::Mitre;
    lip.toward[end]=lip.ends[end]==End::Clip?bestDir:lip.n;
}
// Where the sheet's end lies at distance r out from the riser.
Point endPoint(const Lip &lip,int end,float r) {
    Point v=end==0?lip.a:lip.b,n=lip.n;
    switch(lip.ends[end]) {
    case End::Mitre: {
        Point m=lip.toward[end];float k=r/(1+dot(n,m));
        return {v.x+(n.x+m.x)*k,v.y+(n.y+m.y)*k};
    }
    case End::Clip: {
        Point d={(lip.b.x-lip.a.x)/lip.length,(lip.b.y-lip.a.y)/lip.length},c=lip.toward[end];
        float t=-r*cross(n,c)/cross(d,c);
        t=std::clamp(t,-2*r,2*r);
        return {v.x+n.x*r+d.x*t,v.y+n.y*r+d.y*t};
    }
    default: return {v.x+n.x*r,v.y+n.y*r};
    }
}
// The cross-sections for the radius asked, kept under a third of the drop.
void shapeLip(Lip &lip,float radius) {
    float r=std::min(radius,lip.drop/3);
    lip.radius=r;lip.rings.clear();
    for(int k=0;k<=arcSegments;++k) {
        float phi=k*(doomPi/2)/arcSegments,out=r*std::sin(phi);
        lip.rings.push_back({endPoint(lip,0,out),endPoint(lip,1,out),lip.top-r+r*std::cos(phi),r*phi});
    }
    lip.rings.push_back({endPoint(lip,0,r),endPoint(lip,1,r),lip.bottom,r*doomPi/2+(lip.top-r-lip.bottom)});
}
void shapeLips() {
    builtRadius=settings.waterfallLips;
    for(Lip &lip:lips)shapeLip(lip,(float)builtRadius);
}
}

void findWaterLips() {
    lips.clear();lipOfSide.assign(2*(size_t)numlines,-1);builtRadius=-1;
    const bool log=M_CheckParm((char*)"-waterlipslog")>0;
    std::vector<std::string> moves=findMovers();
    int sidesSeen=0,square=0;
    std::vector<std::string> reasons;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        for(int side=0;side<2;++side) {
            int texture=fallTexture(line,side);
            if(!texture)continue;
            ++sidesSeen;
            const side_t &s=sides[line.sidenum[side]];
            const sector_t *other=side?line.frontsector:line.backsector;
            int sector=int(s.sector-sectors),upper=other?int(other-sectors):-1;
            float drop=other?units(other->floorheight-s.sector->floorheight):0;
            std::string reason;
            if(!other)reason="one-sided, falls from the ceiling";
            else if(!moves[sector].empty())reason="lower step moves ("+moves[sector]+")";
            else if(!moves[upper].empty())reason="upper step moves ("+moves[upper]+")";
            else if(drop<=0)reason="no step";
            else if(drop<lowestDrop)reason="drop under "+std::to_string((int)lowestDrop);
            else if(!liquidFloor(*other))reason="upper floor not liquid";
            else if(s.sector->ceilingheight<other->floorheight)reason="lower ceiling under the lip";
            else {
                Lip lip{i,side,sector,upper};
                sideFrame(line,side,lip.a,lip.b,lip.n,lip.length);
                lip.top=units(other->floorheight);lip.bottom=units(s.sector->floorheight);lip.drop=drop;
                // The curtain must stand in the lower step, not through a wall in front.
                float r=std::min(6.0f,drop/3),mx=(lip.a.x+lip.b.x)/2+lip.n.x*r,my=(lip.a.y+lip.b.y)/2+lip.n.y*r;
                if(R_PointInSubsector((fixed_t)(mx*FRACUNIT),(fixed_t)(my*FRACUNIT))->sector!=s.sector)reason="no room in front";
                else {lipOfSide[(size_t)i*2+side]=(int)lips.size();lips.push_back(lip);}
            }
            if(!reason.empty())++square;
            if(log) {
                char name[9]={};R_TextureName(texture,name);
                float ax=units(line.v1->x),ay=units(line.v1->y),bx=units(line.v2->x),by=units(line.v2->y);
                char text[256];
                snprintf(text,sizeof text,"waterlip line %d side %d (%.0f,%.0f)-(%.0f,%.0f) length %.0f %s sector %d -> %d drop %.0f: ",
                         i,side,ax,ay,bx,by,std::hypot(bx-ax,by-ay),name,sector,upper,drop);
                reasons.push_back(text+(reason.empty()?std::string("lip"):"square, "+reason));
            }
        }
    }
    // The ends, once every lip is known (a mitre needs its neighbour).
    std::vector<std::vector<int>> atVertex(numvertexes);
    for(int i=0;i<numlines;++i) {atVertex[lines[i].v1-vertexes].push_back(i);atVertex[lines[i].v2-vertexes].push_back(i);}
    for(Lip &lip:lips)for(int end=0;end<2;++end)finishEnd(lip,end,atVertex);
    if(!log)return;
    static const char *endNames[]={"mitre","clip","open"};
    for(const std::string &r:reasons) {
        fprintf(stderr,"%s",r.c_str());
        int line=0,side=0;
        if(sscanf(r.c_str(),"waterlip line %d side %d",&line,&side)==2&&lipOfSide[(size_t)line*2+side]>=0) {
            const Lip &lip=lips[lipOfSide[(size_t)line*2+side]];
            fprintf(stderr," (ends %s, %s)",endNames[(int)lip.ends[0]],endNames[(int)lip.ends[1]]);
        }
        fprintf(stderr,"\n");
    }
    fprintf(stderr,"waterlips: episode %d map %d: %d sides of falling water, %zu lips, %d square\n",gameepisode,gamemap,sidesSeen,lips.size(),square);
}

std::vector<std::string> waterMovers() {return findMovers();}

float waterLipReach(int line,int side) {
    if(!settings.waterfallLips||lipOfSide.empty()||line<0||line>=numlines)return 0;
    int index=lipOfSide[(size_t)line*2+side];
    if(index<0)return 0;
    if(builtRadius!=settings.waterfallLips)shapeLips();
    return lips[index].radius;
}

// The sheet over one lip, in the riser's own batch: its art and pegging carried down
// the unrolled profile, its baked light read from the riser's strip at the same place
// along the line and the same height, and caps closing the open ends.
void addWaterLip(const line_t &line,int side,int texture,float anchor,float light,unsigned seed) {
    if(!settings.waterfallLips||texture<=0||lipOfSide.empty())return;
    int index=lipOfSide[(size_t)(&line-lines)*2+side];
    if(index<0)return;
    if(builtRadius!=settings.waterfallLips)shapeLips();
    const Lip &lip=lips[index];
    if(lip.radius<=0)return;
    int tex=texturetranslation[texture];
    Image &image=wallImage(tex);
    auto &out=batches[tex];
    size_t first=out.size();
    const sector_t *lower=&sectors[lip.sector],*upper=&sectors[lip.upper];
    unsigned mode=sectorMode(lower);
    // The top of the bend belongs to the water above: the segments facing more up than out
    // are the upper step's (its sector light, and the shader reads their baked light from its
    // floor, as for any surface facing up); the light level eases from the step's down to the
    // riser's by the bend's angle, so the edge turns into the fall without a dark band.
    float upperLight=roomPulse(upper,lighting(upper));
    float u0=units(sides[line.sidenum[side]].textureoffset),v0=anchor-lip.top;
    Point d={(lip.b.x-lip.a.x)/lip.length,(lip.b.y-lip.a.y)/lip.length};
    auto vertex=[&](Point p,float z,float u,float v,float along,float level=-1,unsigned owner=0) {
        Vertex x{p.x,p.y,z,u,v,level<0?light:level,owner?owner:mode};
        bakeWallCoordinates(line,side,std::clamp(along,0.0f,lip.length),x,true);
        x.statics=seed;
        return x;
    };
    auto at=[&](Point p,float z,float down,float turned,unsigned owner) {
        float along=dot({p.x-lip.a.x,p.y-lip.a.y},d);
        float ease=std::clamp(turned/(doomPi/2),0.0f,1.0f);ease=ease*ease*(3-2*ease);
        return vertex(p,z,u0+along,v0+down,along,upperLight+(light-upperLight)*ease,owner);
    };
    for(size_t k=0;k+1<lip.rings.size();++k) {
        const Ring &p=lip.rings[k],&q=lip.rings[k+1];
        // How far each ring has turned from the floor's level toward the fall.
        float tp=k<=(size_t)arcSegments?k*(doomPi/2)/arcSegments:doomPi/2,tq=k+1<=(size_t)arcSegments?(k+1)*(doomPi/2)/arcSegments:doomPi/2;
        unsigned owner=(tp+tq)/2<doomPi/4?sectorMode(upper):mode;
        quad(out,at(p.a,p.z,p.down,tp,owner),at(p.b,p.z,p.down,tp,owner),at(q.b,q.z,q.down,tq,owner),at(q.a,q.z,q.down,tq,owner));
    }
    // An open end: the profile's own shape closes the gap between curtain and riser, a fan
    // from the riser's foot; the art runs out from the riser, pegged as the riser is.
    for(int end=0;end<2;++end) {
        if(lip.ends[end]!=End::Open)continue;
        Point v=end?lip.b:lip.a;
        float along=end?lip.length:0;
        Vertex foot=vertex(v,lip.bottom,u0+along,anchor-lip.bottom,along);
        for(size_t k=0;k+1<lip.rings.size();++k) {
            Point p=end?lip.rings[k].b:lip.rings[k].a,q=end?lip.rings[k+1].b:lip.rings[k+1].a;
            float pr=std::hypot(p.x-v.x,p.y-v.y),qr=std::hypot(q.x-v.x,q.y-v.y);
            out.push_back(foot);
            out.push_back(vertex(p,lip.rings[k].z,u0+along+pr,anchor-lip.rings[k].z,along));
            out.push_back(vertex(q,lip.rings[k+1].z,u0+along+qr,anchor-lip.rings[k+1].z,along));
        }
    }
    lampGlow(out,first,lower,image);
}
}
