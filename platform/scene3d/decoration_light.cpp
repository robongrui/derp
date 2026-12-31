/* The static light a decoration that blocks light takes: its own samples
   at its own place, traced past itself. */
#include "internal.h"

namespace doom3d {
// The mobj behind each of bakeMap.things, in the same order (syncBakeThings).
static std::vector<const mobj_t*> sources;
static std::unordered_map<const mobj_t*,int> indexOf;
// Each one's two samples, as a grid cell's, at its own x,y. A decoration blocks the baked light,
// so the grid's cells under and behind it lie in its own shadow, and blending them it shadowed
// itself: a statue a step behind its torch took half the torch's light. Baked with the grid
// (bakeStaticGrid, staticSerial) and not kept in the bake cache. Traced on the processor, like
// every sample of the grid: the graphics card's bakes (floors, walls, bounce) still see it whole.
static std::vector<StaticCell> cells;
static unsigned cellsSerial=~0u,cellsLevel=~0u;

void forgetBakeThings() {sources.clear();indexOf.clear();}
void noteBakeThing(const mobj_t *thing) {indexOf[thing]=(int)sources.size();sources.push_back(thing);}
// thing's index in bakeMap.things, or -1. A freed decoration's memory taken by another thing
// elsewhere is not the decoration.
int bakeThingOf(const mobj_t *thing) {
    auto found=indexOf.find(thing);
    if(found==indexOf.end()||sources.size()!=bakeMap.things.size())return -1;
    const BakeThing &t=bakeMap.things[found->second];
    return t.x==units(thing->x)&&t.y==units(thing->y)?found->second:-1;
}
// Its samples with every other blocker in the way, as the grid's are taken: 32 above its floor
// (half the room in a low one) and 96 above it in a room taller than 112.
static StaticCell traceDecoration(const BakeMap &map,int index) {
    const BakeThing &t=map.things[index];
    if(t.sector<0||t.sector>=(int)map.sectors.size())return {};
    bakeIgnoreThing=index;
    StaticCell cell=staticCellAtPoint(map,t.x,t.y,t.sector);
    bakeIgnoreThing=-1;
    return cell;
}
void bakeDecorationLight() {
    cells.clear();cellsSerial=staticSerial;cellsLevel=levelSerial;
    if(bakeGrid.empty()||sources.size()!=bakeMap.things.size()||bakeMap.things.empty())return;
    uint64_t start=SDL_GetTicksNS();
    cells.resize(bakeMap.things.size());
    parallelFor((int)cells.size(),[&](int n) {cells[n]=traceDecoration(bakeMap,n);});
    fprintf(stderr,"3D light grid: %zu decorations lit past themselves in %.1f ms.\n",cells.size(),(SDL_GetTicksNS()-start)/1e6);
}
const StaticCell *decorationCell(int index) {
    if(cellsSerial!=staticSerial||cellsLevel!=levelSerial||index<0||index>=(int)cells.size()||!cells[index].used)return nullptr;
    return &cells[index];
}
// A re-bake's new grid cells (relight.cpp, a door or a lamp shot out): each decoration that
// blends one of them is traced again, against the level as it stands now.
void relightDecorations(const std::vector<size_t> &changed) {
    if(changed.empty()||cells.empty()||cellsSerial!=staticSerial||cells.size()!=bakeMap.things.size())return;
    std::vector<char> marked(staticGrid.size(),0);
    for(size_t i:changed)if(i<marked.size())marked[i]=1;
    uint64_t start=SDL_GetTicksNS();
    int again=0;
    for(size_t n=0;n<cells.size();++n) {
        const BakeThing &t=bakeMap.things[n];
        int x0=(int)std::floor((t.x-mapOrigin[0])/staticCell-0.5f),y0=(int)std::floor((t.y-mapOrigin[1])/staticCell-0.5f);
        bool near=false;
        for(int k=0;k<4&&!near;++k) {   // the cells gridStatic would blend there
            int cx=x0+(k&1),cy=y0+(k>>1);
            near=cx>=0&&cy>=0&&cx<staticWidth&&cy<staticHeight&&marked[(size_t)cy*staticWidth+cx];
        }
        if(near) {cells[n]=traceDecoration(bakeMap,(int)n);++again;}
    }
#ifdef DOOM_DEVTOOLS
    if(again&&getenv("DERP_RELIGHT"))fprintf(stderr,"relight: %d decorations lit again in %.2f ms.\n",again,(SDL_GetTicksNS()-start)/1e6);
#else
    (void)start;
#endif
}
} // namespace doom3d
