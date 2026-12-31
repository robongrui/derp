// Water following the level's flow (scene3d/water_flow.cpp): a floor of moving water carries
// the flow at its corners in vSun, in texels a tic in the flat's own frame, flagged by vTint.z
// -3, with its sector's steady current along the flat's east in -vTint.r.
// The steady current scrolls the flat on and on, as the game scrolls its own currents. Only
// what the flow does beyond it (bending, slowing at a bank, speeding into a lip) is carried by
// two copies half a period apart, blended, each fading out before it starts over: carried
// forever, texels on a bend would drift apart and tear the picture. Inside a sector running
// with its current the two copies agree, so nothing starts over there; carrying all the flow
// on the copies made Raven's streaked flowing water visibly reset (2026-11-25). It slides
// smoothly with each tic (snapped to whole texels, slow water jumped and shook), and the long
// period keeps the hand-over from pulsing. (One copy per texel instead was salt-and-pepper noise.)
// flowOther: where the second copy is read; flowShare: the first copy's part;
// flowShift: how far the stronger copy's picture came from (texels), for the crests (flowSheen).
#define FLOW_FLOORS   // world/shore.glsl's flowShoreRipple needs these
vec2 flowShift=vec2(0.0),flowOther=vec2(0.0);
float flowShare=1.0;
const float flowPeriod=64.0;   // tics

bool flowingFloor() {return HAS_LIQUID&&vTint.z<-2.5&&(vMode&MODE_SPRITE)==0u;}
// The water's own steady current in the world, map units a tic: its speed (-vTint.r) along the
// eighth its flat is turned to (vTint.z -3 less it). For the shore ripples (world/shore.glsl).
vec2 flowSteadyWorld() {
    float a=round(-3.0-vTint.z)*0.78539816;
    return vec2(cos(a),sin(a))*(-vTint.r);
}

vec2 flowAlong(vec2 uv) {
    // The flow where the pixel is: the picture bends smoothly along it. (Read at each texel's
    // middle instead, neighbouring texels slid by different amounts and the picture broke into
    // a mosaic once it moved by fractions of a texel.)
    vec2 f=vSun,steady=vec2(-vTint.r,0.0),beyond=f-steady;
    float tic=floor(c.fog.w*35.0);
    vec2 travelled=mod(steady*tic,64.0);   // flats repeat every 64 texels
    float p0=fract(tic/flowPeriod),p1=fract(tic/flowPeriod+0.5);
    flowShare=1.0-abs(2.0*p0-1.0);   // none as the first copy starts over, all at mid-period
    vec2 first=travelled+beyond*p0*flowPeriod,second=travelled+beyond*p1*flowPeriod;
    flowOther=uv-second;
    flowShift=flowShare>=0.5?first:second;
    return uv-first;
}

// Churned water where falls land (water_flow.cpp's churn, in vTint.g below the sheen's -1): pale
// foam in the picture's own frame, so it drifts off with the water, and boiling: a new pattern
// every few tics at the plunge, lasting longer further out where the foam just rides. Clumps of
// 2x2 texels: single texels vanished a few yards off. (Patches from a noise stretched along the
// current were tried instead and judged worse, 2026-11-25.)
float flowChurn() {return clamp(-1.0-vTint.g,0.0,1.0);}
float foamAt(vec2 picture,float churn) {
    ivec2 texel=ivec2(floor(picture*0.5));
    float tic=floor(c.fog.w*35.0);
    float hold=mix(14.0,3.0,churn);   // tics a fleck lasts
    float phase=float(tileHash(texel,0x2545f491u)&255u)/255.0*hold;
    float cycle=floor((tic+phase)/hold);
    float h=float(tileHash(texel+ivec2(int(cycle)*31,int(cycle)*17),0x9e3779b9u)&1023u)/1023.0;
    return h<pow(churn,1.2)*0.8?1.0:0.0;
}
vec3 flowFoam(vec3 color,vec2 first,float churn) {
    // Each copy's flecks at full strength while it leads (weighed by its share they came out half
    // as bright through the hand-over, too faint on a dim pool).
    float foam=max(foamAt(first,churn)*saturate(flowShare*2.0),foamAt(flowOther,churn)*saturate((1.0-flowShare)*2.0));
    // Broken water: darker troughs between the flecks, so pale foam reads on bright streaked water.
    color*=1.0-0.22*churn*(1.0-foam);
    return color+(vec3(1.0)-color)*foam*(0.65+0.3*churn);
}
