/* Planets in the sky (F4 Graphics > Sky and air > Sky > Planets): a painted planet drawn
   instead as a real body, sky/planet.glsl. A sphere, a thin ring with a gap and a moon at
   infinity, lit by one sun nobody sees, the painted ones filled over with the sky beside them.

   Known paintings only, matched by their texels (the hash below), never by name: Back to
   Saturn X episode 1 has one ringed planet and its moon in the same place in all three of
   its skies, and only the light moves: front-ish on the first (MAP01-11), slipping behind
   on the second (MAP12-20), a full eclipse on the third (MAP21-32).

   Episode 2's three skies are a black rock ridge against space (sky/ridge.glsl): a glow behind
   the ridge, dim red, then lava, then gone under a red sky; three flare crosses over the rock
   on the last two; a huge red planet on the last, which rises from behind the ridge across the
   second's maps (our reading); red curtains falling on the last.

   settings.planets: 0 as painted, 1 real: each sky's first map lit as painted, every map after it
   the sun a step on toward the next painting, so it reaches the planet's edge as SKY2 takes over
   and totality as SKY3 does (user: every map a slightly different sun, so it feels natural).
   E2's glow and planet creep the same way. Fixed within a map. Drawing only: nothing here
   reaches the playsim. */
#include "sky_paint.h"
#include <cmath>

namespace doom3d {

namespace {
// Where a planet sits in its painting, in texels (column, row) of the 1024x240 art.
struct SkyPlanetArt {
    uint32_t hash;          // FNV-1a over the composed palette indices, row by row
    int width,height;
    float cx,cy,rx,ry;      // the disc
    float moonX,moonY,moonR;   // moonR 0: none
    float phase;            // the light's angle from the eye's side, degrees: 0 full, 180 eclipse
    float nextPhase;        // where the light has got to when the next sky takes over
    int firstMap,lastMap;   // this sky's maps
    float sun;              // how strong its sun is here
    // Episode 2 (sky/ridge.glsl): 0 a sky of open space, 1 a ridge against it.
    int ridge;
    int shown;              // the planet: 0 none, 1 as painted, 2 rising from behind the ridge over these maps
    float riseFrom;         // rising: its centre's row at this sky's first map (under the ridge)
    float glow[3],glowNext[3];   // the glow behind the ridge, and what it has become when the next sky takes over
    int flares,curtains;
    float planetColour[3];
};
const SkyPlanetArt arts[]={
    // BTSX E1 SKY1TALL: a dark planet lit low from the left, its ring and halo orange.
    {0x011333A6u,1024,240,660,149,19,18,709,135.5f,7,100,172,1,11,1.5f,0,1,0,{},{},0,0,{0.42f,0.17f,0.08f}},
    // SKY2TALL (patch SKY1BTAL): the light slipping behind, a burning rim round a dark disc: the sun at
    // the planet's very edge (172 degrees), the diamond ring.
    {0xC6A31FCBu,1024,240,660,149,19,18,709,135.5f,7,172,180,12,20,1.1f,0,1,0,{},{},0,0,{0.42f,0.17f,0.08f}},
    // SKY3TALL (patch SKY1CTAL): the full eclipse.
    {0x6441C57Eu,1024,240,660,149,19,18,709,135.5f,7,180,180,21,32,1.0f,0,1,0,{},{},0,0,{0.42f,0.17f,0.08f}},
    // BTSX E2 SKY2TALL: black space, haze over the horizon, a dim red glow behind the ridge,
    // brightening toward the lava of the next sky.
    {0x2140E7FEu,1024,240,112,88,89,89,0,0,0,60,60,1,11,1.0f,1,0,0,{0.35f,0.12f,0.07f},{0.95f,0.42f,0.12f},0,0,{0.55f,0.12f,0.07f}},
    // SKY2BTAL: lava behind the ridge, three flare crosses; the red planet rising from behind the ridge.
    {0xB2D011BEu,1024,240,112,88,89,89,0,0,0,60,60,12,20,1.0f,1,2,330,{0.95f,0.42f,0.12f},{0.6f,0.18f,0.07f},1,0,{0.55f,0.12f,0.07f}},
    // SKY2CTAL: the red sky, the red planet as painted, the flares, red curtains falling.
    {0x47B9ED0Cu,1024,240,112,88,89,89,0,0,0,60,60,21,31,1.0f,1,1,0,{0.25f,0.04f,0.03f},{0.25f,0.04f,0.03f},1,1,{0.55f,0.12f,0.07f}},
};
// The flares over E2's ridge (column, row of each cross's middle): one tall, two short.
const float flareAt[3][2]={{293,143},{382,141},{426,152}};

int checkedSky=-1;
const SkyPlanetArt *current=nullptr;

const SkyPlanetArt *artOf(int texture) {
    if(texture==checkedSky)return current;
    checkedSky=texture;current=nullptr;
    const Image &image=wallImage(texture);
    for(const SkyPlanetArt &a:arts) {
        if(image.width!=a.width||image.height!=a.height||image.pixels.size()<(size_t)a.width*a.height*2)continue;
        uint32_t v=0x811C9DC5u;
        for(size_t i=0;i<(size_t)a.width*a.height;++i)v=(v^image.pixels[2*i])*0x01000193u;
        if(v==a.hash){current=&a;break;}
    }
    return current;
}
const SkyPlanetArt *shownArt() {return settings.planets&&skytexture>=0?artOf(skytexture):nullptr;}
// The sky whose light says where the level's sun is: E1's planets with Planets Real; E2's ridge
// skies with Planets As painted too, since their crosses (or none) are in the painting either way.
const SkyPlanetArt *lightingArt() {
    const SkyPlanetArt *a=skytexture>=0?artOf(skytexture):nullptr;
    return a&&(a->ridge||settings.planets)?a:nullptr;
}
// How far through this sky's maps the level is, 0 at its first, toward 1 as the next takes over.
float throughSky(const SkyPlanetArt &a) {return std::clamp((gamemap-a.firstMap)/(float)(a.lastMap+1-a.firstMap),0.0f,1.0f);}
}

bool skyHasPlanet() {return skytexture>=0&&artOf(skytexture)!=nullptr;}
bool skyPlacesSun() {return lightingArt()!=nullptr;}
// E2's first sky (MAP01-11): space and a dim glow behind the ridge, no crosses yet, so no sun.
// The level is night (climate.cpp) until the crosses show on the next sky.
bool skySunless() {const SkyPlanetArt *a=lightingArt();return a&&a->ridge&&!a->flares;}

// All of BTSX's skies above are open space: sky_space.cpp recreates them under Sky depth.
bool skySpaceArt(float planet[4],float moon[3],float &fillRadius,int &donor,bool &ridge) {
    const SkyPlanetArt *a=skytexture>=0?artOf(skytexture):nullptr;
    if(!a)return false;
    planet[0]=a->cx;planet[1]=a->cy;planet[2]=a->rx;planet[3]=a->ry;
    moon[0]=a->moonX;moon[1]=a->moonY;moon[2]=a->moonR;
    ridge=a->ridge!=0;
    fillRadius=ridge?0:2.9f;donor=-170;   // E2's painted planet stays out of the colours another way: it is red sky
    return true;
}

namespace {
// The planet's place in the sky as the level sees it: the way to it (P), and right (R) and up (U)
// across its face.
void planetFrame(const SkyPlanetArt &a,float cy,float P[3],float R[3],float U[3]) {
    float horizonRow,rowScale;skyPlainRows(a.height,horizonRow,rowScale);
    float py=-(a.cx)*2*doomPi/1024.0f,pe=std::atan((horizonRow-cy/a.height)/rowScale);
    P[0]=std::cos(pe)*std::cos(py);P[1]=std::cos(pe)*std::sin(py);P[2]=std::sin(pe);
    R[0]=std::sin(py);R[1]=-std::cos(py);R[2]=0;
    U[0]=-std::sin(pe)*std::cos(py);U[1]=-std::sin(pe)*std::sin(py);U[2]=std::cos(pe);
}
// Where this map's sun stands against the planet (x right, y up, z toward the eye; the way from
// the planet to the sun, and from the level to it: the sun is that far off), its phase (degrees:
// 0 behind the eye, 180 straight behind the planet) and how far the moon has gone along.
void planetLight(const SkyPlanetArt &a,float L[3],float &phase,float &moonShift) {
    phase=a.phase;moonShift=0;
    // Each sky's first map shows it as painted, and every map after it the sun
    // creeps on toward the next painting, arriving where it stands when that sky takes over (SKY1 lit
    // at MAP01 to the edge by MAP12, SKY2 to totality by MAP21, SKY3 total throughout). The moon
    // goes on along its orbit over the whole episode, never snapping back at a change of sky.
    if(settings.planets) {
        phase=a.phase+(a.nextPhase-a.phase)*throughSky(a);
        float episode=std::clamp((gamemap-1)/31.0f,0.0f,1.0f);
        moonShift=(episode-0.5f)*14;
    }
    // From the left and a little above (judged in game). The planet's shadow falls down and to
    // the right, across the ring.
    float p=phase*doomPi/180;
    float lx=-0.92f*std::sin(p),ly=0.39f*std::sin(p),lz=std::cos(p),ll=std::sqrt(lx*lx+ly*ly+lz*lz);
    L[0]=lx/ll;L[1]=ly/ll;L[2]=lz/ll;
}
// E2's planet's row this map: rising from under the ridge across the sky before its own.
float planetRow(const SkyPlanetArt &a) {return a.shown==2?a.riseFrom+(a.cy-a.riseFrom)*throughSky(a):a.cy;}
// E2's glow this map: its own, on toward the next sky's.
void glowNow(const SkyPlanetArt &a,float out[3]) {
    float t=throughSky(a);
    for(int k=0;k<3;++k)out[k]=a.glow[k]+(a.glowNext[k]-a.glow[k])*t;
}
}

// The level's sun under a sky with a planet (Planets Real): the star that lights the planet lights
// the level too, from the same way. Its direction from the planet's place in the sky and its light;
// how much of it reaches the level falls as it slips behind the planet (none at totality: the level
// lies in the planet's shadow); redder as it goes. Under E2's ridge skies the sun comes with the
// crosses: the tallest cross is the sun. Before them (MAP01-11) there is none: the dim glow behind
// the ridge used to light the level from 4 degrees up, and its long shadows made no sense under a
// black sky (user, 2026-11-26); the level is night instead (skySunless, climate.cpp). False where
// the sky has none of these.
bool skyPlanetSun(float &yaw,float &elevation,float &strength,std::array<float,3> &tint) {
    const SkyPlanetArt *a=lightingArt();
    if(!a)return false;
    if(a->ridge) {
        // Under the crosses the tall middle one is the sun: hard white-pink light from high up its beam.
        if(a->flares) {
            float horizonRow,rowScale;skyPlainRows(a->height,horizonRow,rowScale);
            yaw=-(flareAt[1][0]+0.5f)*2*doomPi/1024.0f;
            elevation=std::atan((horizonRow-flareAt[1][1]/a->height)/rowScale);
            strength=0.8f;tint={1.0f,0.84f,0.84f};
            return true;
        }
        // No crosses: no sun. Still placed (at the glow, low) so nothing else reads the painting for
        // one, but it adds nothing.
        yaw=-(skyRidgeGlowColumn()+0.5f)*2*doomPi/1024.0f;
        elevation=4*(float)doomPi/180;
        strength=0;tint={1,1,1};
        return true;
    }
    float L[3],phase,moonShift;planetLight(*a,L,phase,moonShift);
    float P[3],R[3],U[3];planetFrame(*a,a->cy,P,R,U);
    float S[3];for(int k=0;k<3;++k)S[k]=L[0]*R[k]+L[1]*U[k]-L[2]*P[k];
    float behind=std::clamp((phase-164)/14.0f,0.0f,1.0f);behind=behind*behind*(3-2*behind);
    // Going behind, what light there is comes off the burning rim round the planet: from its way,
    // weak and orange, a backlight (Dark Souls 3's eclipse: a warm rim on a cold world).
    for(int k=0;k<3;++k)S[k]+=(P[k]-S[k])*behind;
    float len=std::sqrt(S[0]*S[0]+S[1]*S[1]+S[2]*S[2]);for(float &s:S)s/=std::max(len,1e-4f);
    yaw=std::atan2(S[1],S[0]);elevation=std::max(std::asin(std::clamp(S[2],-1.0f,1.0f)),3*(float)doomPi/180);
    strength=1-0.85f*behind;
    tint={1.0f,0.9f-0.42f*behind,0.75f-0.55f*behind};
    return true;
}

// How total this map's eclipse is, 0 the sun clear of the planet to 1 straight behind it (0 with
// no planet or Planets As painted): the outdoors darken under it (climate.cpp).
float skyPlanetEclipse() {
    const SkyPlanetArt *a=shownArt();
    if(!a||a->ridge)return 0;
    float L[3],phase,moonShift;planetLight(*a,L,phase,moonShift);
    float e=std::clamp((phase-164)/14.0f,0.0f,1.0f);return e*e*(3-2*e);
}

void skyPlanetUniforms(Uniforms &camera) {
    for(auto &v:camera.skyPlanet)for(float &f:v)f=0;
    for(auto &v:camera.skyRidge)for(float &f:v)f=0;
    const SkyPlanetArt *a=shownArt();
    if(!a)return;
    // E2's ridge (sky/ridge.glsl), drawn only where space is recreated (Sky depth): its glow this
    // map, the haze over it, its flares and curtains.
    if(a->ridge) {
        if(!settings.skyLayers)return;   // over the plain painting its planet would stand in front of the rock
        float glow[3];glowNow(*a,glow);
        float *r=camera.skyRidge[0];r[0]=glow[0];r[1]=glow[1];r[2]=glow[2];r[3]=1;
        r=camera.skyRidge[1];r[0]=(float)a->flares;r[1]=(float)a->curtains;r[2]=a->curtains?0.0f:1.0f;   // flares, curtains, swirl (the first two skies)
        r=camera.skyRidge[2];r[0]=flareAt[0][0];r[1]=flareAt[0][1];r[2]=flareAt[1][0];r[3]=flareAt[1][1];
        r=camera.skyRidge[3];r[0]=flareAt[2][0];r[1]=flareAt[2][1];
        if(!a->shown)return;
    }
    float L[3],phase,moonShift;planetLight(*a,L,phase,moonShift);
    // The ring's plane, seen from above at 0.3 of its width, its long axis 28 degrees down to the right.
    const float tilt=28*doomPi/180,open=0.30f,side=std::sqrt(1-open*open);
    bool ringed=!a->ridge;
    float *q=camera.skyPlanet[0];
    q[0]=a->cx;q[1]=planetRow(*a);q[2]=a->rx;q[3]=a->ry;
    q=camera.skyPlanet[1];q[0]=side*std::sin(tilt);q[1]=side*std::cos(tilt);q[2]=open;q[3]=ringed?2.05f:0.0f;   // ring normal, outer radius (0: none)
    q=camera.skyPlanet[2];q[0]=L[0];q[1]=L[1];q[2]=L[2];q[3]=a->sun;
    q=camera.skyPlanet[3];q[0]=a->moonX+moonShift;q[1]=a->moonY-moonShift*0.3f;q[2]=a->moonR;q[3]=-170;   // moon (radius 0: none); donor shift for the fill
    q=camera.skyPlanet[4];q[0]=a->planetColour[0];q[1]=a->planetColour[1];q[2]=a->planetColour[2];q[3]=ringed?1.28f:0.0f;   // planet colour, ring inner radius
    q=camera.skyPlanet[5];q[0]=1.0f;q[1]=0.55f;q[2]=0.2f;q[3]=ringed?2.9f:0.0f;   // halo colour, fill radius (planet radii)
    // The painted moon's own place, for the fill when the moon has moved off it.
    camera.skyRows[2]=a->moonX;camera.skyRows[3]=a->moonY;
}

}
