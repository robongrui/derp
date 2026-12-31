// Open space recreated (scene3d/sky_space.cpp; Sky depth on a space sky, c.skySpace.x 1),
// whole on the sphere so nothing seams overhead: a nebula of warped noise with dark dust lanes
// and a broad brighter band across the sky, coloured by the painting's own colours from
// darkest to brightest (the layers texture's first 32 texels), and stars as crisp points in
// the painting's star colour (texel 32), as many as it had (c.skySpace.y), more where the
// gas glows, the bright ones twinkling a few times a second. c.skySpace.z: how much the
// painting's nebula varies, which the noise's contrast follows.
bool spaceOn() {return c.skySpace.x>0.5&&c.skySpace.x<2.5;}
// BTSX E2: space as sky depth's backdrop, behind the towers its ridge became (sky/depth.glsl's skyDepth).
// Its colours then sit in the layers texture's settings row, texels 64-96.
bool spaceBehind() {return c.skySpace.x>2.5;}
ivec2 spaceColourAt(int i) {return spaceBehind()?ivec2(64+i,textureSize(layers,0).y-layerRows+1):ivec2(i,0);}
// Integer hashing of whole-number points: a sin() hash of big numbers gave a lattice corner
// shared by two cells different values from either side, and every cell's edge showed as a facet.
float spaceHash(vec3 p) {
    ivec3 q=ivec3(floor(p+0.5));
    return float(pcgHash(uint(q.x)*0x8DA6B343u^pcgHash(uint(q.y)*0xD8163841u^pcgHash(uint(q.z)))))*(1.0/4294967296.0);
}
vec3 spaceGradient(vec3 p) {
    return normalize(vec3(spaceHash(p),spaceHash(p+vec3(17.0,59.0,13.0)),spaceHash(p+vec3(43.0,7.0,91.0)))-0.5+1e-4);
}
// Gradient noise: no grid in it, where value noise laid faint squares over the nebula.
float spacePerlin(vec3 p) {
    vec3 i=floor(p),f=fract(p),u=f*f*f*(f*(f*6.0-15.0)+10.0);
    float n000=dot(spaceGradient(i),f),n100=dot(spaceGradient(i+vec3(1,0,0)),f-vec3(1,0,0));
    float n010=dot(spaceGradient(i+vec3(0,1,0)),f-vec3(0,1,0)),n110=dot(spaceGradient(i+vec3(1,1,0)),f-vec3(1,1,0));
    float n001=dot(spaceGradient(i+vec3(0,0,1)),f-vec3(0,0,1)),n101=dot(spaceGradient(i+vec3(1,0,1)),f-vec3(1,0,1));
    float n011=dot(spaceGradient(i+vec3(0,1,1)),f-vec3(0,1,1)),n111=dot(spaceGradient(i+vec3(1,1,1)),f-vec3(1,1,1));
    return mix(mix(mix(n000,n100,u.x),mix(n010,n110,u.x),u.y),mix(mix(n001,n101,u.x),mix(n011,n111,u.x),u.y),u.z);
}
// Octaves of it, each turned so no axis shows through; about -0.7 to 0.7.
float spaceFbm(vec3 p,int octaves) {
    const mat3 turn=mat3(0.00,0.80,0.60,-0.80,0.36,-0.48,-0.60,-0.48,0.64);
    float s=0.0,a=0.5;
    for(int i=0;i<octaves;++i){s+=a*spacePerlin(p);p=turn*p*2.03;a*=0.45;}   // fine octaves quieter: loud, they cut facets
    return s;
}
vec3 spaceRamp(float f) {
    f=saturate(f)*31.0;int i=int(floor(f));
    return mix(texelFetch(layers,spaceColourAt(i),0).rgb,texelFetch(layers,spaceColourAt(min(i+1,31)),0).rgb,f-float(i));
}
// A point of light at centre, radius in screen pixels: a core fading over a couple of pixels, as
// starlight comes through air. Hard-edged points read as a backdrop close by.
float spacePoint(vec2 at,vec2 centre,vec2 perPixel,float radius) {
    float d=length((at-centre)/max(perPixel,vec2(1e-4)));
    return exp(-d*d/(radius*radius*0.9));
}
// One tier of stars, placed by direction (a cube's faces round the eye): cells per unit of a
// face, the chance a cell holds one, its brightness range, its radius in pixels.
vec3 spaceStars(vec3 ray,float cells,float chance,vec2 bright,float radius,float seed,bool twinkle) {
    vec3 a=abs(ray);vec2 face;float id;
    if(a.z>=a.x&&a.z>=a.y){face=ray.xy/a.z;id=ray.z>0.0?1.0:2.0;}
    else if(a.x>=a.y){face=ray.yz/a.x;id=ray.x>0.0?3.0:4.0;}
    else {face=ray.xz/a.y;id=ray.y>0.0?5.0:6.0;}
    vec2 at=face*cells,perPixel=fwidth(at),cell=floor(at);
    // Where two of the cube's faces meet on screen the derivative jumps by hundreds of cells, and
    // every star cell there lit its whole pixel: a dashed line along the seam. No star on a seam.
    if(max(perPixel.x,perPixel.y)>2.0)return vec3(0);
    float s=seed+id*13.0;
    if(spaceHash(vec3(cell,s))>=chance)return vec3(0);
    vec2 centre=cell+0.5+(vec2(spaceHash(vec3(cell,s+1.0)),spaceHash(vec3(cell,s+2.0)))-0.5)*0.6;
    float b=mix(bright.x,bright.y,spaceHash(vec3(cell,s+3.0)));
    if(twinkle)b*=0.72+0.28*spaceHash(vec3(cell,floor(cloudSeconds()*35.0/3.0)));   // every third tic
    vec3 tint=texelFetch(layers,spaceColourAt(32),0).rgb;
    tint=mix(vec3(1.0),tint/max(max(tint.r,tint.g),max(tint.b,1e-3)),0.6+0.4*spaceHash(vec3(cell,s+4.0)));
    float core=spacePoint(at,centre,perPixel,radius*(0.7+0.6*b));
    float glow=b>0.9?0.12*(b-0.9)*spacePoint(at,centre,perPixel,radius*5.0):0.0;   // the brightest bloom a little
    return tint*b*(core+glow);
}
vec3 spaceSky(vec3 ray) {
    vec3 p=ray*2.2;
    vec3 warp=vec3(spaceFbm(p+vec3(1.7,9.2,3.3),3),spaceFbm(p+vec3(8.3,2.8,5.1),3),spaceFbm(p+vec3(4.4,6.6,1.2),3));
    float gas=spaceFbm(p*1.1+warp*1.0,5);   // no finest octave: the gas stays soft at any zoom
    // A broad brighter band across the sky, as a galaxy's plane, bent by the same warp.
    float band=exp(-pow((dot(ray,normalize(vec3(0.35,-0.45,0.82)))+warp.x*0.35)/0.42,2.0));
    float dust=smoothstep(0.0,0.3,spaceFbm(p*3.3+warp*0.9+vec3(2.0,5.0,1.0),5));
    // Through the whole ramp, as the painting's darkest lanes and brightest clouds both show.
    float f=0.4+gas*1.35*c.skySpace.z+band*0.38-dust*0.28*(0.4+band);
    f=mix(f,smoothstep(0.0,1.0,f),0.5);
    vec3 sky=spaceRamp(f);
    float starry=c.skySpace.y*mix(0.6,1.5,saturate(f));
    sky+=spaceStars(ray,380.0,0.010*starry,vec2(0.10,0.35),0.9,7.0,false);
    sky+=spaceStars(ray,150.0,0.020*starry,vec2(0.35,0.8),1.1,31.0,false);
    sky+=spaceStars(ray,55.0,0.030*starry,vec2(0.8,1.5),1.4,57.0,true);
    return sky;
}
// The level's own air in front of space: a thin veil of the nebula's middle colour, thicker toward
// the horizon, lifting the darkest parts and taking a little contrast off (aerial perspective).
// Everything in the sky, planet included, then sits behind the air instead of in front of it.
vec3 spaceAir(vec3 color,vec3 ray) {
    float low=1.0-smoothstep(0.0,0.7,ray.z);
    color=mix(color,spaceRamp(0.55)*1.05,0.08+0.14*low);
    // In a total eclipse the air beyond the shadow's edge is still in sun: all round the horizon
    // a sunset glow (planet.glsl's planetEclipse).
    if(c.skyPlanet[2].w>0.0) {
        float e=smoothstep(0.86,0.995,-c.skyPlanet[2].z);
        float band=1.0-smoothstep(0.0,0.2,ray.z);
        color+=vec3(0.9,0.38,0.14)*band*band*e*0.45;
    }
    return color;
}
