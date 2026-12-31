// Under the sea (c.sea; Game_UnderSea, PLAN-heretic-e3-undersea.md step 6): the light that comes
// down through the water ripples where it lands. Bright lines where two slowly drifting fields
// meet (the same rule as the shafts in the sky, sky/sea.glsl), cast down the light's way onto
// the floor's plane, so walls facing the light take them too and nothing facing away does. In
// whole 4-unit texels and four steps, a tic at a time. (The level's own pool caustics,
// scene3d/caustics.cpp, laid this large were too faint to see.) Returns how much the sun's share
// of the light rises or falls here. Part of world.frag, after world/caustics.glsl.
uint seaHashU(uint v) {uint s=v*747796405u+2891336453u;uint w=((s>>((s>>28u)+4u))^s)*277803737u;return (w>>22u)^w;}
float seaHashW(ivec2 p) {return float(seaHashU(uint(p.x)*1597334677u^seaHashU(uint(p.y))))/4294967295.0;}
float seaNoiseW(vec2 p) {
    ivec2 i=ivec2(floor(p));vec2 f=fract(p);f=f*f*(3.0-2.0*f);
    return mix(mix(seaHashW(i),seaHashW(i+ivec2(1,0)),f.x),mix(seaHashW(i+ivec2(0,1)),seaHashW(i+ivec2(1,1)),f.x),f.y);
}
float seaCaustics(vec3 world,vec3 normal) {
    if(c.sea.w<=0.0)return 0.0;
    vec3 s=vec3(cos(c.fx2.z)*cos(c.outdoor.w),sin(c.fx2.z)*cos(c.outdoor.w),sin(c.outdoor.w));
    float face=saturate(dot(normal,s)*1.5);
    if(face<=0.0)return 0.0;
    vec2 at=(floor((world.xy-world.z*s.xy/max(s.z,0.2))/4.0)+0.5)*4.0;
    float t=c.sea.y;
    float a=seaNoiseW(at/96.0+t*vec2(0.11,0.05)),b=seaNoiseW(at/74.0+vec2(17.3,-4.1)+t*vec2(-0.08,0.1));
    float l=saturate(1.0-abs(a-b)*4.0);
    l=round(l*l*4.0)/4.0;
    return (0.9*l-0.15)*face*c.sea.w;
}
