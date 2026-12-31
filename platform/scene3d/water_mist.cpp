/* Mist plumes where falling water lands (PLAN-water-flow.md stage D, with settings.waterfallFoam):
   a drawn effect, not a simulation. Each landing the network found (water_flow.cpp) is as
   strong as the water it brings times its drop; a short step between strips of a river makes
   none, a well-fed fall of 64 units and more a low plume. The plume is a handful of puffs born
   along the foot of the fall, each on a cycle of its own: it rises a little, drifts out over the
   water the way the water goes, swells and thins out, and is born again elsewhere along the foot.
   Each puff is a loose cloud of spray specks in whole Doom pixels (pixelBlock, the crest pass:
   each brightens what it hangs over in the water's own hue), as the drops off the curtain are,
   and it thins by losing specks, not by fading. (Soft round puffs in the mist pass looked far
   too fine for Doom, 2026-11-26.) Stepped with the tics; only landings near the eye and in view,
   and a capped number of specks a frame. */
#include "internal.h"

namespace doom3d {
namespace {
constexpr int mostSpecks=1400;
// Below this a fall makes no plume: its foam and spray are enough. Strength: the drop over 128
// units, times the water it brings against the level's typical fall (square-rooted, 0.6 to 1.5),
// so a 16-unit step never plumes and a 64-unit fall or taller does.
constexpr float leastStrength=0.25f;
float strengthOf(const WaterLanding &l) {
    return l.drop/128*std::clamp(std::sqrt(waterLandingWater(l.line,l.side)),0.6f,1.5f);
}

float unitHash(uint32_t h) {
    h^=h>>16;h*=0x7feb352du;h^=h>>15;h*=0x846ca68bu;h^=h>>16;
    return (h&0xFFFFFFu)/float(0x1000000);
}
}

void buildWaterMist(const Uniforms &camera) {
    if(!settings.waterfallFoam||camera.effects[2]!=0)return;
    const auto &landings=waterLandings();
    if(landings.empty())return;
    float tic=std::floor(gameSeconds()*TICRATE);
    int specks=0;
    for(size_t k=0;k<landings.size()&&specks<mostSpecks;++k) {
        const WaterLanding &l=landings[k];
        float strength=strengthOf(l);
        if(strength<leastStrength||l.top-l.bottom<24)continue;
        // Water only: lava, slime and blood falls (BTSX's) throw no pale mist.
        if((size_t)l.sector>=sectorMist.size()||!sectorMist[l.sector].liquid||sectorMist[l.sector].thick)continue;
        if(!leafInView(l.leaf))continue;
        float mx=(l.a.x+l.b.x)/2,my=(l.a.y+l.b.y)/2;
        if(std::max(0.0f,std::hypot(mx-camera.eye[0],my-camera.eye[1])-l.length/2)>1024)continue;
        float s=std::min(strength,4.0f);
        int puffs=std::clamp((int)std::lround(l.length/28*(0.5f+s)),1,16);
        int perPuff=(int)std::lround(8+10*std::min(s/1.5f,1.0f));
        float density=0.5f+0.4f*std::min(s/1.5f,1.0f);
        float roof=l.top-4;
        Point d={(l.b.x-l.a.x)/l.length,(l.b.y-l.a.y)/l.length};
        for(int p=0;p<puffs&&specks<mostSpecks;++p) {
            uint32_t seed=(uint32_t)k*2654435761u^(uint32_t)p*0x9e3779b9u;
            float life=80+60*unitHash(seed);
            float since=tic+unitHash(seed^0x51u)*life;
            float cycle=std::floor(since/life),age=since-cycle*life,t=age/life;
            uint32_t born=seed^(uint32_t)cycle*0x632be5abu;   // each life starts somewhere new
            // How many of its specks show: few as it forms, all at its thickest, fewer as it thins.
            float shown=density*std::clamp(t/0.15f,0.0f,1.0f)*(1-std::clamp((t-0.4f)/0.6f,0.0f,1.0f));
            if(shown<=0.01f)continue;
            float along=(0.1f+0.8f*unitHash(born))*l.length;
            float drift=(0.25f+0.2f*unitHash(born^0x7u))*age,aside=(unitHash(born^0x13u)-0.5f)*0.12f*age;
            float cx=l.a.x+d.x*(along+aside)+l.n.x*(8+drift),cy=l.a.y+d.y*(along+aside)+l.n.y*(8+drift);
            float size=(12+28*t)*(0.7f+0.3f*std::sqrt(s));
            float cz=std::min(l.bottom+size*0.4f+0.12f*age,roof-size*0.35f);
            for(int j=0;j<perPuff&&specks<mostSpecks;++j) {
                uint32_t speck=born^(uint32_t)j*0x85ebca6bu;
                if(unitHash(speck^0xa1u)>=shown)continue;
                // A loose ball, flatter than tall, the outer specks lifting a little more.
                float ox=(unitHash(speck^0xb2u)-0.5f)*size,oy=(unitHash(speck^0xc3u)-0.5f)*size*0.7f;
                float oz=(unitHash(speck^0xd4u)-0.5f)*size*0.6f+std::abs(ox)*0.1f*t;
                float x=cx+d.x*ox+l.n.x*oy,y=cy+d.y*ox+l.n.y*oy,z=std::max(l.bottom+1,cz+oz);
                float block=unitHash(speck^0xe5u)<0.3f?2.0f:1.0f;
                pixelBlock(crestVertices,camera,x,y,z,block,1,crestOf(l.sector,0.45f+0.3f*(1-t)),true,nullptr,false,&crestCells);
                ++specks;
            }
        }
    }
}
}
