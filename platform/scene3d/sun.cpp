/* The sun: where it stands over the level and how it shines, placed once
   as the level starts (weather.cpp) and fixed all map long, since its
   light is baked (bake_sun.cpp). Read from the sky texture: its brightest
   columns face the sun (sky.frag maps column x to yaw -x*2pi/(4*width)) and
   also give its tint; the elevation is fixed at 40 degrees, or (Game_Sun
   fromSky) is the height sky.frag shows their brightness at, 3 degrees at
   the least: the light comes from the drawn sun (placeSun). A dark sky
   shines weaker, softer, in its own colour: moonlight. The episode's mood
   can hide it, and a map's DERPINFO can put it where the map wants it
   (placeSun): then the sky gives only its colour and strength. */
#include "internal.h"

namespace doom3d {
std::array<float,3> sunTint={1,1,1};
float sunAzimuth[2]={1,0}; // Horizontal direction toward the sun (sunElevation high).
float sunDirection[3]={0,0,1};
float sunYaw=0,sunGlow=0;
float sunPaintedYaw=0;
// The light's height above the horizon, and the drawn disc's (Game_Sun).
float sunElevation=40*doomPi/180,sunDiscElevation=40*doomPi/180,sunShade=0.3f,sunGain=0;
float sunSpread=0;

namespace {
// The sun as the sky texture paints it.
struct SkySun { float yaw,elevation,discElevation,glow,shade,gain; std::array<float,3> tint; };
SkySun readSky() {
    SkySun out{0,40*doomPi/180,40*doomPi/180,0,0,0,{1,1,1}};
    const Image &sky=wallImage(skytexture);
    const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    // Fourth-power luminance favors highlights over large mid-tone areas.
    std::vector<double> columns(sky.width);
    auto weight=[&](int x,int y,const byte *&rgb) {
        size_t i=(size_t)y*sky.width+x;rgb=palette+sky.pixels[2*i]*3;
        if(!sky.pixels[2*i+1])return 0.0;
        double luma=(0.299*rgb[0]+0.587*rgb[1]+0.114*rgb[2])/255.0;
        return luma*luma*luma*luma;
    };
    for(int x=0;x<sky.width;++x)for(int y=0;y<sky.height;++y) {const byte *rgb;columns[x]+=weight(x,y,rgb);}
    int best=0;double bestScore=-1;
    for(int x=0;x<sky.width;++x) {
        double score=0;
        for(int d=-4;d<=4;++d)score+=columns[(x+d+sky.width)%sky.width];
        if(score>bestScore) {bestScore=score;best=x;}
    }
    double tint[3]={},total=0;
    for(int d=-4;d<=4;++d)for(int y=0;y<sky.height;++y) {
        const byte *rgb;double w=weight((best+d+sky.width)%sky.width,y,rgb);
        for(int c=0;c<3;++c)tint[c]+=rgb[c]/255.0*w;
        total+=w;
    }
    double peak=std::max({tint[0],tint[1],tint[2],1e-9});
    for(int c=0;c<3;++c)out.tint[c]=total>0?(float)(0.5+0.5*tint[c]/peak):1.0f;
    game_sun game;Game_Sun(&game);out.shade=game.shade;out.gain=game.gain;
    float daylight=1;
    if(game.fromSky) {
        // How bright the sky is on average: a grey day sky about 0.34, a
        // dim red one 0.14, night blue under 0.1. Dark skies shine weaker,
        // with softer shadows, in their own (paled) colour: moonlight.
        double sum=0,color[3]={};
        for(int y=0;y<sky.height;++y)for(int x=0;x<sky.width;++x) {
            size_t i=(size_t)y*sky.width+x;if(!sky.pixels[2*i+1])continue;
            const byte *rgb=palette+sky.pixels[2*i]*3;
            sum+=(0.299*rgb[0]+0.587*rgb[1]+0.114*rgb[2])/255.0;
            for(int c=0;c<3;++c)color[c]+=rgb[c];
        }
        daylight=std::clamp((float)(sum/std::max(1,sky.width*sky.height))-0.06f,0.0f,0.24f)/0.24f;
        out.shade*=0.6f+0.4f*daylight;out.gain*=0.35f+0.65f*daylight;
        double top=std::max({color[0],color[1],color[2],1e-9});
        for(int c=0;c<3;++c)out.tint[c]=out.tint[c]*daylight+(float)(0.6+0.4*color[c]/top)*(1-daylight);
    }
    if(game.fromSky&&total>0) {
        // sky.frag: texture row fraction v shows at rise (skyRowHorizon-v)/skyRowScale.
        skyLayersImage();   // which sets them
        double rows=0;
        for(int d=-4;d<=4;++d)for(int y=0;y<sky.height;++y) {const byte *rgb;rows+=weight((best+d+sky.width)%sky.width,y,rgb)*(y+0.5);}
        float horizonRow=skyRowHorizon,rowScale=skyRowScale;
        if(!settings.skyLayers)skyPlainRows(sky.height,horizonRow,rowScale);   // the plain painting's own rows
        float painted=std::atan((horizonRow-(float)(rows/total/sky.height))/rowScale);
        out.elevation=(35+25*std::clamp(painted/(45*doomPi/180),0.0f,1.0f))*doomPi/180;
        out.discElevation=std::max(painted,3*doomPi/180);
    }
    out.yaw=-(best+0.5f)*2*doomPi/1024.0f;   // sky.frag's 1024 texels a turn, whatever the width
    float bright=(float)std::pow(total/(9.0*sky.height),0.25),glow=std::clamp((bright-0.2f)/0.4f,0.0f,1.0f);
    out.glow=glow*glow*(3-2*glow)*daylight; // no sun in a night sky
    return out;
}
}

void placeSun() {
    SkySun sun=readSky();
    sunPaintedYaw=sun.yaw;
    // The map's own sun (DERPINFO sun = angle, height): where it stands, in
    // map angles (0 east, 90 north), the disc drawn there too.
    const derp_map &info=mapInfo();
    // A sky with a planet (sky_planet.cpp, Planets Real): its sun lights the level from where it lights
    // the planet, and space has no hour to move it; going behind the planet, it dims and reddens and
    // at totality is gone. Nobody places it by hand (DERPINFO's sun and Aim the sun are passed over):
    // the planet's light says where it is. The sky draws its disc (sky/space.glsl), not the old one.
    {
        float yaw,elevation,strength;std::array<float,3> tint;
        if(skyPlanetSun(yaw,elevation,strength,tint)) {
            sunPaintedYaw=yaw;
            sunYaw=yaw;sunElevation=sunDiscElevation=elevation;
            sunShade=sun.shade*strength;sunGain=sun.gain*strength;sunTint=tint;
            sunGlow=0;sunSpread=0;
            sunDirection[0]=std::cos(sunYaw)*std::cos(sunElevation);
            sunDirection[1]=std::sin(sunYaw)*std::cos(sunElevation);
            sunDirection[2]=std::sin(sunElevation);
            float flat=std::hypot(sunDirection[0],sunDirection[1]);
            sunAzimuth[0]=sunDirection[0]/flat;sunAzimuth[1]=sunDirection[1]/flat;
            return;
        }
    }
    // Under the sea (Game_UnderSea, Heretic's E3 under its glass dome): no disc, no hour, no map's
    // own sun. The light comes down through the water, bent within 48.6 degrees of straight down
    // by the surface; it leans 20 degrees toward the side the painting is lit from, so beams slant
    // and shadows have a way to fall. Soft: the surface spreads it.
    if(Game_UnderSea()) {
        sunPaintedYaw=sunYaw=sun.yaw;
        sunElevation=sunDiscElevation=70*doomPi/180;
        sunShade=sun.shade;sunGain=sun.gain;sunTint=sun.tint;
        sunGlow=0;sunSpread=0.5f;
        sunDirection[0]=std::cos(sunYaw)*std::cos(sunElevation);
        sunDirection[1]=std::sin(sunYaw)*std::cos(sunElevation);
        sunDirection[2]=std::sin(sunElevation);
        float flat=std::hypot(sunDirection[0],sunDirection[1]);
        sunAzimuth[0]=sunDirection[0]/flat;sunAzimuth[1]=sunDirection[1]/flat;
        return;
    }
    if(info.sun==1) {
        sun.yaw=info.sunAngle*(float)doomPi/180;
        sun.elevation=sun.discElevation=info.sunHeight*(float)doomPi/180;
    }
    // The player's hour and heat (climate.cpp): how high it stands, how it shines.
    climateSun(sun.elevation,sun.discElevation,sun.tint,sun.shade,sun.gain,sun.glow);
    // The light comes from where the sun is seen, however low: shadows and beams point at the disc.
    // (It used to come from higher, 35 degrees and more, to keep walled courtyards out of the shade
    // of a low sun; the beams then missed the sun by that much. A low sun leaves a yard in shadow.)
    sun.elevation=sun.discElevation;
    // And where round the sky (with sky depth, whose mountains no longer
    // wear the painting's light): the painted sun at noon, rising a quarter
    // turn and more to one side of it and setting as far to the other, as
    // the sun crosses a real sky. The map's own hour keeps the painting's.
    if(settings.skyLayers&&info.sun!=1) {
        static const float swing[]={0,100,50,0,-50,-100,0};   // TIME_OWN, dawn .. dusk, night (no sun)
        int hour=climateHour();
        if(hour>=0&&hour<(int)(sizeof(swing)/sizeof(swing[0])))sun.yaw+=swing[hour]*(float)doomPi/180;
    }
    // A sun set for this hour (DERPINFO sun.dusk, as the Aim the sun key writes it in the
    // player's derpinfo.txt): where it stands and how high, the hour's light kept.
    {
        int hour=climateHour();
        if(hour>TIME_OWN&&hour<TIME_NIGHT&&info.hourSun[hour]) {
            sun.yaw=info.hourSunAngle[hour]*(float)doomPi/180;
            sun.elevation=sun.discElevation=info.hourSunHeight[hour]*(float)doomPi/180;
        }
    }
    // Under cloud (overcast, weather.cpp) the sun is a glow spread over the deck, not a disc:
    // what is left of it lights open ground about as much as the shade beside it, so sunlit
    // ground and open shade both sink toward the mapper's level (lightRule: the sun's share of
    // the shade and the gain; the sky light in the bounce loses that shade too), its shadows go
    // soft (sunSpread: the bake's rays fan out) and it shines in the cloud's colour. Light rain
    // under broken cloud (a sunshower) keeps the sun's hard shadows.
    float cover=overcast(),share=1-0.85f*cover;
    sun.shade*=share;sun.gain*=share;
    float soft=std::clamp((cover-0.2f)/0.8f,0.0f,1.0f);soft=soft*soft*(3-2*soft);
    sunSpread=soft>0.02f?soft:0;
    if(cover>0) {
        std::array<float,3> cloud=skyLightColor();
        for(int c=0;c<3;++c)sun.tint[c]+=(cloud[c]-sun.tint[c])*cover;
    }
    sunYaw=sun.yaw;sunElevation=sun.elevation;sunDiscElevation=sun.discElevation;
    sunShade=sun.shade;sunGain=sun.gain;sunTint=sun.tint;
    sunGlow=levelMood().sun?sun.glow:0; // An episode with the sun hidden (Game_Mood).
    sunDirection[0]=std::cos(sunYaw)*std::cos(sunElevation);
    sunDirection[1]=std::sin(sunYaw)*std::cos(sunElevation);
    sunDirection[2]=std::sin(sunElevation);
    float flat=std::hypot(sunDirection[0],sunDirection[1]);
    sunAzimuth[0]=sunDirection[0]/flat;sunAzimuth[1]=sunDirection[1]/flat;
}
} // namespace doom3d
