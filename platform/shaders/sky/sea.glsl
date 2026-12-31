// Heretic's E3 under the sea (c.sea; Game_UnderSea, PLAN-heretic-e3-undersea.md steps 3 to 5):
// past the dome's glass the sea, as a diver on the bottom sees it looking up. Straight up the
// surface's bright window (Snell's: light from the air comes in only within 48.6 degrees of
// straight down), rippled by its waves, its edge breaking up; past it the surface a mirror of the
// dark water. Light fades with the way it travels through the water, red first, so the window is
// near white, the water round it cyan, and toward the horizon the painting's deep blue: the
// painting is what water too deep to see through looks like, and the surface's light comes in
// over it as the way gets shorter. Shafts of light hang in the water, bright where the waves
// focus it (a caustic at the surface, followed down the light's way), and the glass shows: a
// green cast, a lit line along each rib, the water behind wobbling a little near the frame.
// Whole Doom pixels (the ray snapped as Phobos' space is), a tic at a time (c.sea.y). Units are
// the dome's radius (c.skyShape.x); the surface stands c.sea.z of them over the eye.
// Part of sky.frag, after sky/dome_frame.glsl.
bool seaSky() {return c.sea.x>0.0&&c.skyLayers.w>0.0&&domeSky();}
float seaClock() {return c.sea.y;}
float seaHash(ivec2 p) {return float(pcgHash(uint(p.x)*1597334677u^pcgHash(uint(p.y))))/4294967295.0;}
float seaNoise(vec2 p) {
    ivec2 i=ivec2(floor(p));vec2 f=fract(p);f=f*f*(3.0-2.0*f);
    return mix(mix(seaHash(i),seaHash(i+ivec2(1,0)),f.x),mix(seaHash(i+ivec2(0,1)),seaHash(i+ivec2(1,1)),f.x),f.y);
}
// The painted bands sway (sky/depth.glsl's depthSky): each row a whole number of texels aside,
// in waves of three paces and lengths, so no two bands move alike.
float seaSway(float row) {
    float t=seaClock(),y=floor(row);
    return floor(2.2*sin(y*0.19+t*0.8)+1.3*sin(y*0.071-t*0.47+1.7)+0.6*sin(y*0.37+t*1.3+4.1)+0.5);
}
// The surface's waves at s (across the surface, in dome radii) and their normal.
float seaHeight(vec2 s,float t) {
    return 0.55*seaNoise(s*3.0+t*vec2(0.11,0.05))+0.3*seaNoise(s*7.3+t*vec2(-0.09,0.13)+5.1)
          +0.15*seaNoise(s*15.1+t*vec2(0.21,-0.08)+9.7);
}
vec3 seaNormal(vec2 s,float t) {
    const float e=0.01;
    float h=seaHeight(s,t);
    vec2 g=vec2(seaHeight(s+vec2(e,0.0),t)-h,seaHeight(s+vec2(0.0,e),t)-h)/e;
    return normalize(vec3(-g*0.055,1.0));
}
// Where the waves focus the light at s, broad enough that a shaft stays itself down a step of
// the march: bands where two drifting fields meet. (Fine lines came out as specks: each step
// along the eye's ray met another one.)
float seaCaustic(vec2 s,float t) {
    float a=seaNoise(s*1.6+t*vec2(0.05,0.02)),b=seaNoise(s*2.1+vec2(17.3,-4.1)+t*vec2(-0.035,0.04));
    float l=saturate(1.0-abs(a-b)*3.0);
    return l*l*l;
}
// The sea and the glass over color (the painting and the frame, as sky.frag has them), v the
// painting's row there (above its top below 0).
vec3 seaOver(vec3 color,vec3 ray,float v,vec2 size) {
    if(!seaSky())return color;
    ivec2 dsize=depthSize();
    vec3 o=c.eye.xyz-c.skyLayers.xyz;
    if(traceDome(o,ray,dsize)>0.0)return color;   // the frame stands this side of glass and sea
    float t=seaClock(),radius=c.skyShape.x;
    float pixel=160.0*c.projection.x;   // Doom pixels a radian
    vec3 r=normalize((floor(ray*pixel)+0.5)/pixel);
    // The glass: where the ray meets the dome, how far from the nearest rib.
    vec3 l=o-domeMiddle();
    float b=dot(l,ray),glassAt=-b+sqrt(max(b*b-dot(l,l)+radius*radius,0.0));
    vec3 g=o+ray*glassAt;
    vec2 way=spireWay(dsize),across=vec2(way.y,-way.x);
    float hw=domeHalfWidth(dsize),da=dot(g.xy,across),dw=dot(g.xy,way);
    float rib=min(abs(da),abs(dw));
    // Near the frame the glass is thicker: what lies behind bends toward the rib.
    vec2 toward=abs(da)<abs(dw)?-across*sign(da):-way*sign(dw);
    float thick=saturate(1.0-(rib-hw)/(2.0*hw));
    r=normalize(r+vec3(toward,0.0)*0.02*thick*thick);
    vec3 tint=vec3(0.92,1.0,0.97);
    float edge=rib<1.3*hw?1.0:0.0;   // the lit line where the glass meets the frame
    vec3 edgeLight=vec3(0.5,0.8,0.9)*0.2*edge;
    if(r.z<=0.0)return color*tint+edgeLight;
    float hs=c.sea.z;
    // The far water: the painting; above its top one colour, its top rows' (mirrored on up, its
    // bands closed into rings round the zenith).
    vec3 top=vec3(0.0);
    for(int i=0;i<16;++i)top+=indexed(image,palette,vec2((float(i)+0.5)*size.x/16.0,size.y*(0.03+0.06*float(i&1))),false,true).rgb;
    vec3 deep=mix(color,top/16.0,smoothstep(0.1,-0.15,v));
    // The surface seen from below.
    float path=hs/max(r.z,1e-3);
    vec3 through=exp(-vec3(0.9,0.33,0.2)*path);
    vec2 s=r.xy/r.z*hs;
    vec3 n=seaNormal(s,t);
    vec3 up=refract(r,-n,1.333);
    vec3 sunW=sunDir();
    vec3 airSun=vec3(sunW.xy*1.333,0.0);airSun.z=sqrt(max(1.0-dot(airSun.xy,airSun.xy),0.0));
    vec3 surface=deep*0.75;   // past the critical angle: the dark water below, mirrored
    if(dot(up,up)>0.5) {
        float f=0.02+0.98*pow(1.0-saturate(dot(up,n)),5.0);
        vec3 above=mix(vec3(0.55,0.75,0.85),vec3(1.0,1.05,1.05),saturate(up.z))*1.4;
        float sun=saturate(dot(up,airSun));
        above+=vec3(1.0,0.95,0.85)*pow(sun,300.0)*6.0;   // the sun, broken up by the ripples
        surface=above*(1.0-f)+deep*0.75*f;
    }
    color=surface*through+deep*(1.0-through);
    // Shafts in the water, from the glass out toward the surface: at each step the light that
    // came down to it, bright where the waves focused it, dimmed on its way down and on to the eye.
    float t0=1.0,t1=min(path,6.0),glow=0.0;
    for(int i=0;i<12;++i) {
        float at=mix(t0,t1,(float(i)+0.5)/12.0);
        vec3 p=r*at;
        float below=max(hs-p.z,0.0);
        glow+=seaCaustic(p.xy+sunW.xy/max(sunW.z,0.2)*below,t)*exp(-0.5*below-0.6*at);
    }
    color+=vec3(0.45,0.85,1.0)*glow*(t1-t0)/12.0*0.9;
    return color*tint+edgeLight;
}
