#version 450
#extension GL_GOOGLE_include_directive : require
#include "common.glsl"
layout(set=2,binding=0) uniform sampler2D cloud;
layout(set=2,binding=1) uniform sampler2D depth;
layout(std140,set=3,binding=0) uniform Camera CAMERA_BLOCK c;
layout(location=0) out vec4 outColor;
#include "whiteout.glsl"
#include "fog_bank.glsl"
#include "light_curve.glsl"
#include "height_fog.glsl"
#include "weather_fog.glsl"
void main() {
    float d=texelFetch(depth,ivec2(gl_FragCoord.xy),0).r;
    float sceneZ=c.projection.z*c.projection.w/(c.projection.w-d*(c.projection.w-c.projection.z));
    float layerZ=dot(vWorld-c.eye.xyz,c.forward.xyz);
    vec3 delta=vWorld-c.eye.xyz;
    float distance=length(delta);
    float transmission=exp(-heightFogTau(c.eye.z,vWorld.z,distance,c.fog.x,c.fog.y,c.fog.z))*fogWeatherThrough(distance);
    if((vMode&MODE_SUNBEAM)!=0u) {
        // Sunbeam ribbon (buildShafts), added to the scene: u runs across
        // (-1..1), v from the floor (0) to past the opening (1). Soft at the
        // sides, the ends and where it meets geometry, faded near the eye, with
        // cloud noise drifting up the beam a step per tic. The result keeps
        // to 1/32 steps on an ordered dither in Doom pixels, the dither
        // shifted by the ribbon's number: a beam is many ribbons deep, each
        // faint enough to be a step or two, and on one dither they all lit
        // the same pixels, so the beam was that stipple many times over
        // instead of their sum (shifted, the stipples fill each other in).
        float across=1.0-vUV.x*vUV.x;
        // The ends fade over a set distance, not a share of the beam: a tall
        // beam that lost its upper half to the fade stopped in mid air, well
        // short of the opening its light came through.
        float reach=float((vMode>>MODE_SUNBEAM_LENGTH_SHIFT)&255u)*8.0,at=vUV.y*reach;
        float along=smoothstep(0.0,min(24.0,reach*0.25),at)*(1.0-smoothstep(reach-min(64.0,reach*0.5),reach,at));
        float near=smoothstep(16.0,80.0,distance)*saturate((sceneZ-layerZ)/24.0);
        float tic=floor(c.fog.w*35.0);
        float noise=textureLod(cloud,vec2(dot(vWorld.xy,vec2(0.7071)),vWorld.z-tic*0.35)/112.0,0.0).r;
        float glow=vLight*across*across*along*near*(0.5+noise)*0.05;
        if((vMode&MODE_SUNBEAM_SMOOTH)!=0u) {
            // A lighthouse's beam: one broad shaft of air, not many stacked faint ones, so no steps
            // or stipple (smooth air, as the fog), and the dust in it only a light drift.
            glow=vLight*across*along*near*(0.85+0.3*noise)*0.05;
        } else {
        float shift=float((vMode>>MODE_SUNBEAM_SEED_SHIFT)&255u)*0.618034;
        glow=floor(glow*32.0+fract(bayer4(ivec2(floor(gl_FragCoord.xy/max(c.fx2.x,1.0))))+shift))/32.0;
        }
        // With eye adaptation's shoulder the beam's colour goes over the same curve as the walls (common.glsl):
        // opened up for a dark room it stood at 1.7 times its colour, past white, and the doorway it
        // shines through went one flat white.
        vec3 beam=vTint*c.fx.x;
        if(EYE_LONG_ON&&c.effects.z==0.0) beam=toneCurve(beam,2.0,false,EYE_LONGER);
        float weight=glow*(1.0-whiteout(vWorld,false));   // lost in a blizzard (whiteout.glsl)
        // Under the newer tone in an 8-bit scene the beam is screened over the picture (frame.cpp's
        // shaftScreenPipeline): premultiplied here, its colour kept under white.
        if(EYE_LONG_ON&&c.shadowSkip.z==0.0) {outColor=vec4(min(beam*transmission,vec3(1.0))*weight,weight);return;}
        outColor=vec4(beam*transmission,weight);
        return;
    }
    float soft=saturate((sceneZ-layerZ)/8.0);
    // Suppress sheets edge-on and soften the camera crossing a layer.
    soft*=smoothstep(0.025,0.18,abs(delta.z)/max(distance,0.001));
    soft*=smoothstep(0.0,3.0,abs(delta.z));
    vec2 uv=vWorld.xy/160.0+vec2(c.fog.w*0.009,c.fog.w*0.005)+vUV;
    float noise=textureLod(cloud,uv,0.0).r;
    float alpha=vLight*(0.25+noise*0.75)*soft;
    // In the fog bank (fog_bank.glsl) far sheets sink into it, and where a
    // blast or a torch has opened it (bankClear) the sheets are gone too.
    if(c.bank.w>0.0) alpha*=bankNear(vWorld).a*bankClear(vWorld.xy);
    alpha*=1.0-whiteout(vWorld,(vMode&MODE_MIST_OUTSIDE)!=0u);   // and in a blizzard's whiteout (whiteout.glsl)
    // The mist's own colour is lit by the level's light (its tint): shown as the walls behind it
    // are (light_curve.glsl). The sunbeams above are glow added over the scene: as they were.
    vec3 tint=lightCurveOn()?lightCurve(vTint,c.fx.x):vTint;
    vec3 shown=mix(fogHaze(c.fx.yzw),tint,transmission)*c.fx.x;
    if(EYE_LONG_ON&&c.effects.z==0.0) shown=toneCurve(shown,2.0,c.shadowSkip.z>0.0,EYE_LONGER);   // as the walls behind it (common.glsl)
    outColor=vec4(shown,alpha);
}
