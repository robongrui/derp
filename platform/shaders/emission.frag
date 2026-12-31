#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// A separate depth-tested pass selects emission, so ordinary bright artwork
// and the HUD never become bloom sources. Dark geometry still occludes it.
layout(set=2,binding=0) uniform sampler2D image;
layout(set=2,binding=1) uniform sampler2D palette;
layout(set=2,binding=2) uniform sampler2D nextImage;
// The shore map, caustic pattern, sector heights and camera feed the glowing
// liquid edges (edgeStrip in world/shore.glsl), so they bloom like the edge
// textures they copy. Storage buffers follow the samplers in SPIR-V but the
// uniform blocks in SDL_gpu's Metal layout.
layout(set=2,binding=3) uniform sampler2D shore;
layout(set=2,binding=4) uniform sampler2D causticPattern;
#ifdef METAL
#define SECTOR_BINDING 2
#else
#define SECTOR_BINDING 5
#endif
layout(std430,set=2,binding=SECTOR_BINDING) readonly buffer Sectors { vec4 sectorInfo[]; };
layout(std140,set=3,binding=0) uniform Blend { float blend; };
layout(std140,set=3,binding=1) uniform Camera CAMERA_BLOCK c;
layout(location=0) out vec4 outColor;
#include "indexed.glsl"
#include "world/shore.glsl"
#include "whiteout.glsl"
#include "fog_bank.glsl"
// The bloom is laid over the finished view, so it sinks into the weather as
// the glow it comes from does (world.frag), or lamps and screens stood sharp
// in the fog: the fog bank as seen from the eye's, glowing (it cuts through
// a little), and a blizzard's whiteout (a map surface out under the sky in
// full, the rest as much as is round the eye).
float shownThroughWeather(bool outside) {
    float shown=1.0-whiteout(vWorld,outside);
    if(c.bank.w>0.0) shown*=bankAlong(vWorld,c.bank.x,c.bank.y,c.bank.z,1.0).a;
    return shown;
}
void main() {
    // The sky (blend below 0: gpu3d/frame.cpp's drawBloom) hides the glow behind it and leaves alpha
    // at 0, as where nothing is drawn; the world and the weapon leave 1. The eye's meter reads that
    // alpha to weigh the world alone (frame.cpp's meterQueue).
    if(blend<0.0) {outColor=vec4(0);return;}
    bool sprite=(vMode&MODE_SPRITE)!=0u;
    vec4 color=indexed(image,palette,vUV,false,!sprite);
    if(blend>0.0) color=mix(color,indexed(nextImage,palette,vUV,false,true),blend);
    if(color.a<0.45) discard;
    // Glowing eyes bloom; a spectre's stay hidden.
    float eyes=(vMode&(MODE_GLOWING_EYES|MODE_FUZZ))==MODE_GLOWING_EYES?eyeGlow(image,vUV)*0.6:0.0;
    float e=sprite?((vMode&(MODE_PICKUP|MODE_PICKUP_GLOW))==(MODE_PICKUP|MODE_PICKUP_GLOW)?0.3:eyes):mix(maskAt(image,vUV,true),blend>0.0?maskAt(nextImage,vUV,true):0.0,blend);
    if(!sprite&&(vMode&MODE_DEAD_GLOW)!=0u) e=0.0; // A shot-out lamp or screen.
    if(!sprite&&(vMode&MODE_STAINED_GLASS)!=0u) e=0.0; // Stained glass: no bloom, so its shards' glints show.
    if(!sprite) e*=unpackUnorm4x8(vLampTint).a; // A fading sector's lamps (lampGlow).
    if(!sprite&&(vMode>>MODE_SECTOR_SHIFT)>0u&&(uint(c.flashlightTint.w)&FEATURE_GLOW_EDGES)!=0u) {
        vec3 normal=normalize(cross(dFdx(vWorld),dFdy(vWorld)));
        if(dot(normal,c.eye.xyz-vWorld)<0.0) normal=-normal;
        vec3 paint;float glow;
        if(abs(normal.z)<=0.5&&edgeStrip(vWorld,normal,vUV.x,paint,glow)>0.0&&glow>e) {color.rgb=paint;e=glow;}
    }
    // White strips glow in every channel at once and wash the view out up
    // close; colored bulbs keep their full bloom.
    float hi=max(color.r,max(color.g,color.b)),lo=min(color.r,min(color.g,color.b));
    float neutral=1.0-saturate((hi-lo)/max(hi,0.001)*2.0);
    uint sector=(vMode>>MODE_SECTOR_SHIFT);
    // Nothing glowing stays black (it still hides the glow behind it): no weather to look through.
    if(e>0.0) e*=shownThroughWeather(!sprite&&sector>0u&&sectorInfo[sector-1u].w>0.0);
    outColor=vec4(color.rgb*e*2.5*(1.0-0.6*neutral),1);
}
