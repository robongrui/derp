#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
// Debris: flat colored billboards; tint is the lit color, light the opacity.
// SOLID: the crosshair. HEAT: hot-air volumes lower the target's alpha to
// 1-heat (alpha-only writes, MIN blending); present.frag shimmers there.
#include "height_fog.glsl"
layout(location=0) out vec4 outColor;
#if !defined(SOLID)&&!defined(HEAT)
layout(std140,set=3,binding=0) uniform Camera CAMERA_BLOCK c;   // (the world's still bound; the bloom pass pushes its own: drawBloom)
#include "weather_fog.glsl"
#include "light_curve.glsl"
#include "sky/sheet_cells.glsl"
#include "lamp_sheet.glsl"
#endif
void main() {
#ifdef SOLID
    outColor=vec4(0.85,1,0.85,0.8);
#elif defined(HEAT)
    outColor=vec4(0,0,0,1.0-saturate(vLight));
#else
    // The rain round a lamp (lamp_sheet.glsl), added over the scene.
    if((vMode&MODE_LAMP_SHEET)!=0u) {outColor=vec4(lampSheet(),1.0);return;}
    // Out under the sky the far walls meet the horizon's colour (world.frag's outdoor haze); particles out
    // there go the same way, or far off they stood dark against the haze, black specks in Doom 2's bright
    // first map (the user). (Without the yard's enclosure: a little more haze in a closed courtyard.)
    vec3 color=vTint;
    // A mote or a speck is its paint times the light where it hangs (particleColour), folded into one
    // tint: under the curve (light_curve.glsl) the whole tint goes through it as if it were light, so it
    // does not stand dark before the walls behind it. That lifts a dark-painted speck a little more
    // than its light alone would. The weather lit by daylight goes with the sky (below): as it was.
    if(lightCurveOn()&&(vMode&MODE_PARTICLE_DAYLIT)==0u) color=lightCurve(color,c.fx.x);
    if((vMode&MODE_PARTICLE_OUTSIDE)!=0u&&c.haze.w>0.0) {
        float way=length(vWorld-c.eye.xyz);
        color=mix(color,c.haze.rgb*c.fx.x,c.haze.w*0.6*(1.0-exp(-max(way-256.0,0.0)/1400.0)));
    }
    // The fog between the eye and the particle, and the eye's exposure, as on the surfaces
    // behind it (world.frag): the fog's own grey, without the lights' glow in it. In a dark
    // room the fog greys the walls, and the motes stood before them pure black, unfogged.
    if(c.effects.z==0.0) {
        float way=length(vWorld-c.eye.xyz);
        if(c.materials.z>0.0&&way>0.01) {
            float through=exp(-heightFogTau(c.eye.z,vWorld.z,way,c.fog.x,c.fog.y,c.fog.z));
            color=color*through+fogHaze(c.fx.yzw)*(1.0-through);
            color=mix(c.bankColor.rgb*max(c.phobos.w,1.0),color,fogWeatherThrough(way));   // the fog weather (weather_fog.glsl), as the world takes it
        }
        // The weather is lit by daylight: at its scale (c.phobos.w), as the sky it falls through is,
        // then over the same tone curve (sky.frag). Exposed but left at the level's light, rain went a
        // dull grey against the sky when the eye closed down for the daylight (the user).
        if((vMode&MODE_PARTICLE_DAYLIT)!=0u) color=toneCurve(color*c.fx.x*max(c.phobos.w,1.0),c.phobos.w,c.shadowSkip.z>0.0,EYE_LONGER);
        // With eye adaptation's shoulder the motes in a room take the walls' curve too (they had none).
        else color=EYE_LONG_ON?toneCurve(color*c.fx.x,2.0,c.shadowSkip.z>0.0,EYE_LONGER):color*c.fx.x;    }
    outColor=vec4(color,vLight);
#endif
}
