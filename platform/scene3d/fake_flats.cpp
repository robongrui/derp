/* Vanilla's fake flats: a sector whose every upper (or lower) wall that would show is left
   without a texture shows, in Doom's own renderer, the plane of the sector behind it in its
   place: that plane bleeds across the gap. Maps build on it: BTSX E1 MAP01's box under a
   ceiling at 2048 inside a trim at -32 reads as one low ceiling; a pit with bare lowers reads
   as the floor around it (deep water, invisible platforms). Drawn true, the gaps open onto the
   void past the map and the far ceiling or floor stands where none was meant. Here such a
   sector's ceiling (floor) is drawn, and baked, at its neighbour's height with its flat, while
   its own lies beyond it, where the gap is deep for the plane's width (findFakeFlats), a plane
   shared by sectors joined without walls counted as one; the playsim keeps the real heights.
   Found once at load. */
#include "internal.h"
#include <unordered_map>

namespace doom3d {
// Per sector, [floor, ceiling]: the sector whose plane shows over this one's, or -1.
static std::vector<int> fakeFlats[2];

void findFakeFlats() {
    std::vector<int> found[2];
    for(int ceiling=0;ceiling<2;++ceiling) {
        found[ceiling].assign(numsectors,-1);
        auto height=[&](const sector_t &s){return ceiling?s.ceilingheight:s.floorheight;};
        auto pic=[&](const sector_t &s){return ceiling?s.ceilingpic:s.floorpic;};
        // One plane may run over several sectors joined with no wall between them (BTSX E2 MAP04's
        // hall under a ceiling at 5000: only its outer ones meet the room at 192). They are one fake
        // or none: one of them alone, drawn low, left the others as holes up to the real height, or
        // put a low patch in a room the map means tall.
        std::vector<int> groupOf(numsectors,-1);   // the first sector of its group
        std::vector<int> group;
        for(int first=0;first<numsectors;++first) {
            if(groupOf[first]>=0)continue;
            group.assign(1,first);groupOf[first]=first;
            if(pic(sectors[first])==skyflatnum)continue;   // a sky pit is meant to show sky
            for(size_t k=0;k<group.size();++k) {
                const sector_t &s=sectors[group[k]];
                for(int n=0;n<s.linecount;++n) {
                    const line_t *line=s.lines[n];
                    if(!line->backsector)continue;
                    const sector_t *other=line->frontsector==&s?line->backsector:line->frontsector;
                    int o=int(other-sectors);
                    if(groupOf[o]<0&&height(*other)==height(sectors[first])&&pic(*other)!=skyflatnum) {groupOf[o]=first;group.push_back(o);}
                }
            }
            // The plane's narrowest width: the bleed hides it only where the gap is deep for that.
            float box[4]={1e9f,1e9f,-1e9f,-1e9f},shallowest=1e9f;
            std::unordered_map<int,float> gaps;   // neighbour: the length of bare gap onto it
            bool fake=true;
            for(int index:group) {
                const sector_t &sector=sectors[index];
                for(int n=0;n<sector.linecount&&fake;++n) {
                    const line_t *line=sector.lines[n];
                    for(const vertex_t *v:{line->v1,line->v2}) {
                        box[0]=std::min(box[0],units(v->x));box[1]=std::min(box[1],units(v->y));
                        box[2]=std::max(box[2],units(v->x));box[3]=std::max(box[3],units(v->y));
                    }
                    if(!line->backsector) {fake=false;break;}   // a solid wall rises to the real height
                    if(line->frontsector==line->backsector)continue;
                    bool front=line->frontsector==&sector;
                    const side_t &mine=sides[line->sidenum[front?0:1]];
                    const sector_t *other=front?line->backsector:line->frontsector;
                    if(groupOf[other-sectors]==first)continue;
                    bool shows=ceiling?other->ceilingheight<sector.ceilingheight:other->floorheight>sector.floorheight;
                    if(!shows)continue;
                    // A textured gap is a wall the map means; a sky behind bleeds sky, as now.
                    if((ceiling?mine.toptexture:mine.bottomtexture)!=0||pic(*other)==skyflatnum) {fake=false;break;}
                    // Its plane must stay between this sector's floor and ceiling.
                    if(ceiling?other->ceilingheight<=sector.floorheight:other->floorheight>=sector.ceilingheight) {fake=false;break;}
                    gaps[int(other-sectors)]+=(float)std::hypot((double)line->dx,(double)line->dy);
                    shallowest=std::min(shallowest,units(ceiling?sector.ceilingheight-other->ceilingheight:other->floorheight-sector.floorheight));
                }
                if(!fake)break;
            }
            // The gap is seen from the plane's side alone: from under (over) it, or across it at its far
            // walls. Deep for its width (the box under a shaft, a narrow pit), those far walls hide the
            // plane from every side and vanilla shows the neighbour's straight across. Shallow for it (a
            // pool, a ceiling a step higher), the plane shows past the near edge: it stays drawn true.
            float narrowest=std::min(box[2]-box[0],box[3]-box[1]);
            if(!fake||gaps.empty()||shallowest<narrowest*0.5f)continue;
            int best=-1;float most=-1;
            for(const auto &[other,length]:gaps) if(length>most||(length==most&&other<best)) {best=other;most=length;}
            for(int index:group)found[ceiling][index]=best;
        }
    }
    // A neighbour that is fake in turn shows what it shows: follow the chain to a real plane.
    for(int ceiling=0;ceiling<2;++ceiling) {
        fakeFlats[ceiling].assign(numsectors,-1);
        for(int s=0;s<numsectors;++s) {
            int shown=found[ceiling][s];
            for(int step=0;step<8&&shown>=0&&found[ceiling][shown]>=0&&found[ceiling][shown]!=s;++step)shown=found[ceiling][shown];
            if(shown!=s)fakeFlats[ceiling][s]=shown;
        }
    }
    int counts[2]={};
    for(int ceiling=0;ceiling<2;++ceiling)for(int v:fakeFlats[ceiling])counts[ceiling]+=v>=0;
    fprintf(stderr,"3D fake flats: %d ceilings and %d floors show their neighbour's plane.\n",counts[1],counts[0]);
}
int fakeFlatOf(int sector,bool ceiling) {
    const auto &table=fakeFlats[ceiling];
    return sector>=0&&(size_t)sector<table.size()?table[sector]:-1;
}
// own: the sector's height; shown, floor and top: its neighbour's and its own floor and ceiling.
float fakeFlatHeight(bool ceiling,float own,float shown,float floor,float top) {
    return ceiling?std::max(std::min(own,shown),floor):std::min(std::max(own,shown),top);
}
float drawnHeight(int sector,bool ceiling) {
    const sector_t &s=sectors[sector];
    float own=units(ceiling?s.ceilingheight:s.floorheight);
    int shown=fakeFlatOf(sector,ceiling);
    if(shown<0)return own;
    const sector_t &o=sectors[shown];
    return fakeFlatHeight(ceiling,own,units(ceiling?o.ceilingheight:o.floorheight),units(s.floorheight),units(s.ceilingheight));
}
const sector_t *drawnFlatSector(const sector_t *sector,bool ceiling) {
    int shown=fakeFlatOf(int(sector-sectors),ceiling);
    if(shown<0)return sector;
    const sector_t &o=sectors[shown];
    bool beyond=ceiling?o.ceilingheight<sector->ceilingheight:o.floorheight>sector->floorheight;
    return beyond?&o:sector;
}
} // namespace doom3d
