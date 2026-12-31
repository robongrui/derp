/* Caustic and shoreline maps around liquids, built at level load. */
#include "internal.h"

namespace doom3d {
// Caustics on walls near liquids: map cells hold the liquid's sector (r, and
// g's low 7 bits), whether it glows by itself (g's top bit: nukage, slime,
// lava), its tint at full brightness in 3-3-2 bits (b) and a proximity (a),
// so the shader can follow the light on the water as it changes. It spreads through open cells whose
// floors sit near the liquid surface, so ledges and closed doors stop it;
// void cells take their strongest neighbor for the walls on their boundary. The pattern
// is every animation frame of the level's most common liquid flat, stacked,
// keeping how far each texel (softened over its 3x3 neighbors, so lone bright
// texels drop out) rises above the flat's mean brightness, so the ripples are
// the WAD's own wave streaks and animate in step with the floor.
// Each frame has causticLayers rows of 64x64: 0 that plain pattern; 1-4 real
// caustics at causticHeights above the water, from reading the softened
// brightness as wave height and bouncing overhead light off it (8x8 rays per
// texel, splatted where they land; denser landing is brighter); 5-6 the wave
// slope in x and y around 128. The wave strength comes from the flat's own
// curvature (its 70th percentile) so the lines sharpen causticFocus units up;
// stored is how far the landing light exceeds the even spread, full at 4x.
constexpr float causticRange=96,causticFocus=40;
constexpr int causticLayers=7;
constexpr float causticHeights[4]={8,24,48,96};
std::vector<int> causticFrames;int causticSpeed=0;
// Map blocks near a liquid, for nearLiquid (gpu3d/draw.cpp's quiet triangles): 16 cells a side,
// marked round every cell the caustic map or the shore map holds anything in, two cells out, as
// world.frag samples them linearly and a cell aside along the normal. One set per map, each built
// with its map.
constexpr int liquidBlock=16;
static std::vector<uint8_t> causticNear,shoreNear;
static void markNear(std::vector<uint8_t> &near,int x,int y) {
    int across=(mapWidth+liquidBlock-1)/liquidBlock,down=(mapHeight+liquidBlock-1)/liquidBlock;
    if(near.size()!=(size_t)across*down)near.assign((size_t)across*down,0);
    for(int by=std::max(0,y-2)/liquidBlock;by<=std::min(mapHeight-1,y+2)/liquidBlock;++by)
        for(int bx=std::max(0,x-2)/liquidBlock;bx<=std::min(mapWidth-1,x+2)/liquidBlock;++bx)near[(size_t)by*across+bx]=1;
}
bool nearLiquid(float x0,float y0,float x1,float y1) {
    if(causticNear.empty()&&shoreNear.empty())return false;
    int across=(mapWidth+liquidBlock-1)/liquidBlock;
    auto cell=[](float v,float origin,int size){return std::clamp((int)std::floor((v-origin)/mapCell),0,size-1);};
    int cx0=cell(x0,mapOrigin[0],mapWidth),cx1=cell(x1,mapOrigin[0],mapWidth),cy0=cell(y0,mapOrigin[1],mapHeight),cy1=cell(y1,mapOrigin[1],mapHeight);
    for(int by=cy0/liquidBlock;by<=cy1/liquidBlock;++by)for(int bx=cx0/liquidBlock;bx<=cx1/liquidBlock;++bx) {
        size_t at=(size_t)by*across+bx;
        if((at<causticNear.size()&&causticNear[at])||(at<shoreNear.size()&&shoreNear[at]))return true;
    }
    return false;
}
// The caustic map's second layer, per cell: where its water lies and how that water moves, read
// at the liquid cell its light comes from (origin; world/caustics.glsl):
// r the way to that water as an angle (0-254 a full turn from east), 255 where the cell is water;
// g, b the water's steady current (water_flow.cpp, as drawn) in map units a tic, 128 + 32 per unit;
// a how stirred it is (0-255): by its current, and most where a fall lands, by the fall's strength
// as its mist plume takes it (water_mist.cpp), fading over landingReach from the foot.
constexpr float landingReach=128;
static std::vector<std::array<uint8_t,4>> causticFlow(const std::vector<size_t> &origin,const std::vector<int> &source) {
    size_t count=(size_t)mapWidth*mapHeight;
    std::vector<std::array<uint8_t,4>> out(count,{255,128,128,0});
    auto middle=[&](size_t i){return Point{mapOrigin[0]+(float(i%mapWidth)+0.5f)*mapCell,mapOrigin[1]+(float(i/mapWidth)+0.5f)*mapCell};};
    // Stir of each liquid cell, from its current and the falls landing near it.
    std::vector<float> stir(count,-1);
    const auto &landings=waterLandings();
    auto stirAt=[&](size_t i,int sector) {
        if(stir[i]>=0)return stir[i];
        float vx=0,vy=0,s=0;
        if(waterSteadyCurrent(sector,vx,vy))s=0.6f*std::clamp(std::hypot(vx,vy)/1.5f,0.0f,1.0f);
        Point p=middle(i);
        for(const WaterLanding &l:landings) {
            if(l.sector!=sector||l.length<=0)continue;
            float strength=std::clamp(l.drop/128*std::clamp(std::sqrt(waterLandingWater(l.line,l.side)),0.6f,1.5f),0.0f,1.0f);
            float ax=p.x-l.a.x,ay=p.y-l.a.y,dx=(l.b.x-l.a.x)/l.length,dy=(l.b.y-l.a.y)/l.length;
            float along=std::clamp(ax*dx+ay*dy,0.0f,l.length),out2=std::hypot(ax-dx*along,ay-dy*along);
            float near=1-out2/landingReach;
            if(near>0)s=std::max(s,strength*near*near);
        }
        return stir[i]=s;
    };
    for(size_t i=0;i<count;++i) {
        if(source[i]<0||origin[i]==SIZE_MAX)continue;
        size_t o=origin[i];
        std::array<uint8_t,4> &cell=out[i];
        if(o!=i) {
            Point a=middle(i),b=middle(o);
            float angle=std::atan2(b.y-a.y,b.x-a.x);
            if(angle<0)angle+=6.2831853f;
            cell[0]=(uint8_t)(std::lround(angle/6.2831853f*255)%255);
        }
        float vx=0,vy=0;
        waterSteadyCurrent(source[i],vx,vy);
        cell[1]=(uint8_t)std::clamp(std::lround(128+vx*32),0L,255L);
        cell[2]=(uint8_t)std::clamp(std::lround(128+vy*32),0L,255L);
        cell[3]=(uint8_t)std::lround(std::clamp(stirAt(o,source[i]),0.0f,1.0f)*255);
    }
    return out;
}
void buildCaustics() {
    causticTexture=nullptr;causticPattern=nullptr;causticFrames.clear();causticSpeed=0;causticNear.clear();
    uint64_t start=SDL_GetTicksNS();
    size_t count=(size_t)mapWidth*mapHeight;
    std::vector<float> distance(count,causticRange),height(count,0);
    std::vector<int> source(count,-1);
    std::vector<size_t> origin(count,SIZE_MAX);   // the liquid cell each cell's light comes from
    using Entry=std::pair<float,size_t>;
    std::priority_queue<Entry,std::vector<Entry>,std::greater<Entry>> queue;
    ensureWaterIce();
    for(size_t i=0;i<count;++i) {
        int s=seamCells[i].own;
        if(s==noSector||!sectorMist[s].liquid||sectors[s].floorpic==skyflatnum)continue;
        if(waterIceCell(i)>=0.55f)continue;   // frozen over in the cold (water_ice.cpp): no light moves under it
        distance[i]=0;height[i]=units(sectors[s].floorheight);source[i]=s;origin[i]=i;queue.push({0.0f,i});
    }
    if(queue.empty())return;
    size_t liquidCells=queue.size();
    while(!queue.empty()) {
        auto [d,i]=queue.top();queue.pop();
        if(d>distance[i])continue;
        int x=int(i%mapWidth),y=int(i/mapWidth);
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
            int nx=x+dx,ny=y+dy;
            if((!dx&&!dy)||nx<0||ny<0||nx>=mapWidth||ny>=mapHeight)continue;
            size_t n=(size_t)ny*mapWidth+nx;int s=seamCells[n].own;
            if(s==noSector)continue;
            float floor=units(sectors[s].floorheight);
            if(floor>height[i]+32||floor<height[i]-64||units(sectors[s].ceilingheight)-floor<8)continue;
            float next=d+mapCell*(dx&&dy?1.4142f:1.0f);
            if(next>=distance[n])continue;
            distance[n]=next;height[n]=height[i];source[n]=source[i];origin[n]=origin[i];queue.push({next,n});
        }
    }
    // Light thrown off the water travels straight: a cell whose water is round a corner (the back
    // of a pillar, the far side of a pool's rim; the spread above walks round them) gets none.
    // A line from the cell's middle to its water's, in half-cell steps, through open cells only.
    auto sees=[&](size_t from,size_t to) {
        float x0=float(from%mapWidth)+0.5f,y0=float(from/mapWidth)+0.5f,x1=float(to%mapWidth)+0.5f,y1=float(to/mapWidth)+0.5f;
        int steps=(int)std::ceil(std::max(std::abs(x1-x0),std::abs(y1-y0))*2);
        for(int k=1;k<steps;++k) {
            float t=float(k)/steps;
            int x=(int)std::floor(x0+(x1-x0)*t),y=(int)std::floor(y0+(y1-y0)*t);
            if(seamCells[(size_t)y*mapWidth+x].own==noSector)return false;
        }
        return true;
    };
    for(size_t i=0;i<count;++i)if(source[i]>=0&&origin[i]!=i&&!sees(i,origin[i]))source[i]=-1;
    // What moves the water each cell's light comes from (the second layer, causticFlow below).
    std::vector<std::array<uint8_t,4>> flow=causticFlow(origin,source);
    std::vector<uint8_t> cells(count*4,0);
    for(size_t i=0;i<count;++i) {
        if(source[i]<0||source[i]>=32768)continue;
        const auto &mist=sectorMist[source[i]];const auto &color=mist.color;
        float peak=std::max({color[0],color[1],color[2],0.01f}),proximity=1-distance[i]/causticRange;
        auto level=[&](int c,int steps){return (int)std::lround(std::clamp(color[c]/peak,0.0f,1.0f)*steps);};
        cells[4*i]=(uint8_t)(source[i]&255);
        cells[4*i+1]=(uint8_t)((source[i]>>8)|(mist.toxic||mist.hot?128:0));
        cells[4*i+2]=(uint8_t)(level(0,7)<<5|level(1,7)<<2|level(2,3));
        cells[4*i+3]=(uint8_t)std::lround(proximity*proximity*255);
    }
    // Two layers, the second below the first (map rows mapHeight on): per cell where its water
    // lies and how that water moves (causticFlow). Void cells take both from the same neighbour.
    cells.resize(count*8,0);
    for(size_t i=0;i<count;++i)if(source[i]>=0&&source[i]<32768)std::copy_n(flow[i].data(),4,&cells[4*(count+i)]);
    std::vector<uint8_t> dilated=cells;
    for(int y=0;y<mapHeight;++y)for(int x=0;x<mapWidth;++x) {
        size_t i=(size_t)y*mapWidth+x;if(seamCells[i].own!=noSector)continue;
        for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx) {
            int nx=x+dx,ny=y+dy;if(nx<0||ny<0||nx>=mapWidth||ny>=mapHeight)continue;
            size_t n=(size_t)ny*mapWidth+nx;
            if(seamCells[n].own!=noSector&&cells[4*n+3]>dilated[4*i+3]) {
                std::copy_n(&cells[4*n],4,&dilated[4*i]);std::copy_n(&cells[4*(count+n)],4,&dilated[4*(count+i)]);
            }
        }
    }
    std::map<int,int> flatUse;
    for(int i=0;i<numsectors;++i)if(sectorMist[i].liquid)++flatUse[sectors[i].floorpic];
    int pic=std::max_element(flatUse.begin(),flatUse.end(),[](const auto &a,const auto &b){return a.second<b.second;})->first,lump=firstflat+pic;
    causticFrames={pic};int next=pic;causticSpeed=P_PicAnimationNext(false,pic,&next);
    while(causticSpeed>0&&next!=pic&&causticFrames.size()<32) {causticFrames.push_back(next);P_PicAnimationNext(false,next,&next);}
    size_t frames=causticFrames.size();
    std::vector<byte> pattern;
    std::vector<float> luma(4096*frames,0);float mean=0,peak=0;
    const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    for(size_t f=0;f<frames;++f) {
        int frameLump=firstflat+causticFrames[f];
        if(W_LumpLength(frameLump)<4096)continue;
        const byte *pixels=(const byte*)W_CacheLumpNum(frameLump,PU_CACHE);
        for(int i=0;i<4096;++i) {
            const byte *c=palette+pixels[i]*3;
            luma[f*4096+i]=0.299f*c[0]+0.587f*c[1]+0.114f*c[2];
        }
        std::array<float,4096> soft;
        for(int y=0;y<64;++y)for(int x=0;x<64;++x) {
            float sum=0;
            for(int dy=-1;dy<=1;++dy)for(int dx=-1;dx<=1;++dx)sum+=luma[f*4096+((y+dy)&63)*64+((x+dx)&63)]*(dx||dy?1.0f:2.0f);
            soft[y*64+x]=sum/10;mean+=sum/10;peak=std::max(peak,sum/10);
        }
        std::copy(soft.begin(),soft.end(),luma.begin()+f*4096);
    }
    mean/=4096.0f*frames;
    std::vector<float> wave(luma.size()),slope(luma.size()*2),curvature;
    for(size_t i=0;i<luma.size();++i)wave[i]=(luma[i]-mean)/std::max(peak-mean,0.001f);
    float steepest=0.001f;
    for(size_t f=0;f<frames;++f) {
        auto h=[&](int x,int y){return wave[f*4096+(y&63)*64+(x&63)];};
        for(int y=0;y<64;++y)for(int x=0;x<64;++x) {
            size_t i=f*4096+y*64+x;
            slope[2*i]=(h(x+1,y)-h(x-1,y))/2;slope[2*i+1]=(h(x,y+1)-h(x,y-1))/2;
            steepest=std::max({steepest,std::abs(slope[2*i]),std::abs(slope[2*i+1])});
            float xx=h(x+1,y)-2*h(x,y)+h(x-1,y),yy=h(x,y+1)-2*h(x,y)+h(x,y-1);
            float xy=(h(x+1,y+1)-h(x-1,y+1)-h(x+1,y-1)+h(x-1,y-1))/4;
            curvature.push_back(std::abs((xx+yy)/2)+std::sqrt((xx-yy)*(xx-yy)/4+xy*xy));
        }
    }
    std::nth_element(curvature.begin(),curvature.begin()+curvature.size()*70/100,curvature.end());
    float bend=1/(causticFocus*std::max(curvature[curvature.size()*70/100],0.001f));
    pattern.assign(4096*frames*causticLayers,0);
    auto row=[&](int layer,size_t f){return pattern.data()+(layer*frames+f)*4096;};
    for(size_t f=0;f<frames;++f) {
        byte *plain=row(0,f);
        for(int i=0;i<4096;++i) {
            plain[i]=(byte)std::lround(std::clamp(wave[f*4096+i],0.0f,1.0f)*255);
            for(int axis=0;axis<2;++axis)
                row(5+axis,f)[i]=(byte)std::lround(128+127*std::clamp(slope[2*(f*4096+i)+axis]/steepest,-1.0f,1.0f));
        }
        // Bilinear slope between texel centers, so landing spots move smoothly.
        auto slopeAt=[&](float x,float y,int axis) {
            x-=0.5f;y-=0.5f;int x0=(int)std::floor(x),y0=(int)std::floor(y);float fx=x-x0,fy=y-y0;
            auto at=[&](int xx,int yy){return slope[2*(f*4096+(yy&63)*64+(xx&63))+axis];};
            return (at(x0,y0)*(1-fx)+at(x0+1,y0)*fx)*(1-fy)+(at(x0,y0+1)*(1-fx)+at(x0+1,y0+1)*fx)*fy;
        };
        for(int layer=0;layer<4;++layer) {
            float reach=bend*causticHeights[layer];
            std::array<float,4096> density={};
            for(int y=0;y<64;++y)for(int x=0;x<64;++x)for(int sy=0;sy<8;++sy)for(int sx=0;sx<8;++sx) {
                float px=x+(sx+0.5f)/8,py=y+(sy+0.5f)/8;
                float qx=px+reach*slopeAt(px,py,0)-0.5f,qy=py+reach*slopeAt(px,py,1)-0.5f;
                int x0=(int)std::floor(qx),y0=(int)std::floor(qy);float fx=qx-x0,fy=qy-y0;
                density[(y0&63)*64+(x0&63)]+=(1-fx)*(1-fy)/64;density[(y0&63)*64+((x0+1)&63)]+=fx*(1-fy)/64;
                density[((y0+1)&63)*64+(x0&63)]+=(1-fx)*fy/64;density[((y0+1)&63)*64+((x0+1)&63)]+=fx*fy/64;
            }
            byte *out=row(1+layer,f);
            for(int i=0;i<4096;++i)out[i]=(byte)std::lround(std::clamp((density[i]-1)/3,0.0f,1.0f)*255);
        }
    }
    // Below the frames: the level's glowing edge strip (liquid_edges.cpp), a
    // row holding its height, then its palette index, paint and glow rows,
    // fewer than one frame's rows so the shader still counts the frames.
    int rows=64*(int)(frames*causticLayers);
    if(const EdgeStrip *strip=levelEdgeStrip()) {
        std::vector<byte> header(64,0);header[0]=(byte)strip->height;
        for(const std::vector<byte> *part:{(const std::vector<byte>*)&header,&strip->index,&strip->paint,&strip->glow})pattern.insert(pattern.end(),part->begin(),part->end());
        rows+=1+3*strip->height;
        char name[9];R_TextureName(strip->texture,name);
        fprintf(stderr,"3D liquid edges: %d rows from %s.\n",strip->height,name);
    }
    for(size_t i=0;i<count;++i)if(dilated[4*i+3])markNear(causticNear,int(i%mapWidth),int(i/mapWidth));
    causticTexture=gpuCreateTexture(GpuFormat::RGBA8,mapWidth,mapHeight*2,dilated.data(),mapWidth*4);
    causticPattern=gpuCreateTexture(GpuFormat::R8,64,rows,pattern.data(),64);
    if(!causticTexture||!causticPattern)I_Error((char*)"Could not allocate caustic maps");
    fprintf(stderr,"3D caustics: %zu liquid cells; pattern from %.8s, %zu frames, computed in %.0f ms.\n",liquidCells,lumpinfo[lump].name,frames,(SDL_GetTicksNS()-start)/1e6);
}
// Shorelines: where a liquid meets a wall, a closed door, a higher floor or
// dry ground at its own height (not another liquid, not a drop). Map cells
// hold the signed distance to the nearest such edge, positive on the
// liquid's side, as (d+shoreRange)/(2*shoreRange) in r; the shader samples it
// linearly, which is exact along straight edges, so damp banks keep their
// width however coarse the cells are. g and b's low 6 bits hold that edge's
// liquid sector, b's top bit marks cells with an edge in range, its next one
// edges that take the level's glowing edge strip (a glowing liquid against a
// wall that does not paint its own, paintsOwnEdge), a its tint in 3-3-2 bits
// like causticMap. Lava and other hot liquids have a tint of 0: they ripple
// at their shores but leave no damp.
constexpr float shoreRange=16;
// The texture's reach out over the liquid: the shore ripples drawn by the liquid's
// shader (world/shore.glsl's shoreRipple) run out to 23 units.
constexpr float shoreReach=28;
std::vector<ShoreEdge> shoreEdges;
static std::vector<float> shoreCells;
// Sampled linearly between cell centers like the shore texture, which is
// exact along straight edges; cells with no edge in range read as far away.
float shoreDistanceAt(float x,float y) {
    if(shoreCells.empty())return 1e9f;
    float fx=(x-mapOrigin[0])/mapCell-0.5f,fy=(y-mapOrigin[1])/mapCell-0.5f;
    int x0=(int)std::floor(fx),y0=(int)std::floor(fy);float tx=fx-x0,ty=fy-y0;
    auto cell=[&](int cx,int cy){
        cx=std::clamp(cx,0,mapWidth-1);cy=std::clamp(cy,0,mapHeight-1);
        return std::min(shoreCells[(size_t)cy*mapWidth+cx],2*shoreRange);
    };
    float top=cell(x0,y0)+(cell(x0+1,y0)-cell(x0,y0))*tx,bottom=cell(x0,y0+1)+(cell(x0+1,y0+1)-cell(x0,y0+1))*tx;
    return top+(bottom-top)*ty;
}
void buildShore() {
    shoreTexture=nullptr;shoreEdges.clear();shoreCells.clear();shoreNear.clear();
    size_t count=(size_t)mapWidth*mapHeight;
    std::vector<float> best(count,1e9f);
    std::vector<int> liquidOf(count,-1);
    std::vector<char> glowOf(count,0);
    const EdgeStrip *strip=levelEdgeStrip();
    size_t edges=0;
    // (Out over the liquid as far as the texture holds, and two cells more, so the
    // furthest crest's distance is still a distance and not the edge of the map's reach:
    // it broke up into specks there.)
    float reach=std::max(shoreRange,shoreReach)+2*mapCell;
    for(int i=0;i<numlines;++i) {
        const line_t &line=lines[i];
        float ax=units(line.v1->x),ay=units(line.v1->y),bx=units(line.v2->x),by=units(line.v2->y);
        float ex=bx-ax,ey=by-ay,length2=ex*ex+ey*ey;if(length2<0.01f)continue;
        for(int side=0;side<2;++side) {
            const sector_t *wet=side?line.backsector:line.frontsector,*dry=side?line.frontsector:line.backsector;
            if(!wet||wet==dry)continue;
            int s=(int)(wet-sectors);const auto &mist=sectorMist[s];
            if((!mist.liquid&&!poolFrozen(s))||wet->floorpic==skyflatnum||s>=16384)continue;   // frozen: its strip ices over (shore.glsl)
            float water=units(wet->floorheight);
            if(dry) {
                float floor=units(dry->floorheight),ceiling=units(dry->ceilingheight);
                bool closed=ceiling-floor<8||ceiling<=water+8;
                bool flush=std::abs(floor-water)<=0.5f;
                if(!closed&&(floor<water-0.5f||(flush&&sectorMist[dry-sectors].liquid)))continue;
                // Nor the foot of a step where higher water pours in: no shore to ripple against (its
                // foot foams and rings instead, waterfall_foam.cpp, liquids.cpp). On moving water the
                // ripples drawn in the liquid set crest lines along every such foot (2026-11-25).
                if(!closed&&floor>water+0.5f&&sectorMist[dry-sectors].liquid)continue;
            }
            if(fallTexture(line,side))continue;   // nor a wall of falling water
            ++edges;
            bool glows=strip&&liquidGlowKind(s)==strip->kind;
            if(glows&&line.sidenum[side]>=0) {
                const side_t &wall=sides[line.sidenum[side]];
                for(short texture:{wall.bottomtexture,wall.midtexture})
                    if(texture>0&&paintsOwnEdge(texture,strip->kind))glows=false;
            }
            // Doom's front side is on the line's right: negative cross product.
            float wetSign=side?1.0f:-1.0f,length=std::sqrt(length2);
            shoreEdges.push_back({ax,ay,bx,by,-ey/length*wetSign,ex/length*wetSign,s,fallTexture(line,side)!=0});
            int x0=std::max(0,(int)std::floor((std::min(ax,bx)-reach-mapOrigin[0])/mapCell));
            int x1=std::min(mapWidth-1,(int)std::floor((std::max(ax,bx)+reach-mapOrigin[0])/mapCell));
            int y0=std::max(0,(int)std::floor((std::min(ay,by)-reach-mapOrigin[1])/mapCell));
            int y1=std::min(mapHeight-1,(int)std::floor((std::max(ay,by)+reach-mapOrigin[1])/mapCell));
            for(int y=y0;y<=y1;++y)for(int x=x0;x<=x1;++x) {
                float px=mapOrigin[0]+(x+0.5f)*mapCell,py=mapOrigin[1]+(y+0.5f)*mapCell;
                float t=std::clamp(((px-ax)*ex+(py-ay)*ey)/length2,0.0f,1.0f);
                float d=std::hypot(px-ax-ex*t,py-ay-ey*t);
                size_t index=(size_t)y*mapWidth+x;
                if(d>=reach||d>=std::abs(best[index]))continue;
                float cross=ex*(py-ay)-ey*(px-ax);
                best[index]=cross*wetSign>=0?d:-d;liquidOf[index]=s;glowOf[index]=glows;
            }
        }
    }
    if(!edges)return;
    shoreCells=best;
    std::vector<uint8_t> cells(count*4,0);
    for(size_t i=0;i<count;++i) {
        cells[4*i]=255;
        int s=liquidOf[i];if(s<0)continue;
        markNear(shoreNear,int(i%mapWidth),int(i/mapWidth));
        const auto &color=sectorMist[s].color;
        float peak=std::max({color[0],color[1],color[2],0.01f});
        auto level=[&](int c,int steps){return (int)std::lround(std::clamp(color[c]/peak,0.0f,1.0f)*steps);};
        cells[4*i]=(uint8_t)std::lround(std::clamp((best[i]+shoreRange)/(shoreRange+shoreReach),0.0f,1.0f)*255);
        cells[4*i+1]=(uint8_t)(s&255);
        cells[4*i+2]=(uint8_t)((s>>8)|128|(glowOf[i]?64:0));
        // Hot liquids ripple at their shores but leave no damp: tint 0.
        cells[4*i+3]=sectorMist[s].hot?0:(uint8_t)(level(0,7)<<5|level(1,7)<<2|level(2,3));
    }
    shoreTexture=gpuCreateTexture(GpuFormat::RGBA8,mapWidth,mapHeight,cells.data(),mapWidth*4);
    if(!shoreTexture)I_Error((char*)"Could not allocate the shore map");
    fprintf(stderr,"3D shorelines: %zu liquid edges.\n",edges);
}
void causticsShutdown() {causticTexture=nullptr;causticPattern=nullptr;shoreTexture=nullptr;shoreEdges.clear();shoreCells.clear();causticNear.clear();shoreNear.clear();}
} // namespace doom3d
