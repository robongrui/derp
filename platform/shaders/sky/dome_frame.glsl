// The dome's frame (Heretic's E3 under the sea, Game_UnderSea; PLAN-heretic-e3-undersea.md):
// the spire sky_spire.cpp finds is one of its ribs, and the painting shows it four times
// round, so four ribs stand where the four copies did and arch over, two crossing arches
// meeting straight overhead. A sphere of the near ring's radius (c.skyShape.x, where the spire
// stood) round the reference eye, its foot on the sky's floor; a rib is the band of the sphere
// within its painted half-width of one of two upright planes through the middle. No search:
// one hit on the sphere and two distances. The face is the painted rib's: each height's run
// squeezed across the band, as painted up to the painting's top, then rows from the rib's
// middle repeated on up the arc. Part of sky.frag, after sky/spire.glsl.
bool domeSky() {return spireSky()&&spireTexel().a>0.5;}
// The sphere's middle, in the reference eye's frame (sky/depth.glsl's o).
vec3 domeMiddle() {return vec3(0.0,0.0,floorHeight());}
// The rib's half-width in world units: its painted run at the horizon row.
float domeHalfWidth(ivec2 size) {
    int y=clamp(int(skyHorizon()*float(size.y)),int(spireTexel().g*255.0),size.y-1);
    vec2 run=spireRun(y,size);
    return (run.y-run.x+1.0)*0.5*radPerColumn(size)*c.skyShape.x;
}
// How far along ray from o a rib stands (-1: between them).
float traceDome(vec3 o,vec3 ray,ivec2 size) {
    vec3 l=o-domeMiddle();
    float r=c.skyShape.x,b=dot(l,ray),k=dot(l,l)-r*r,disc=b*b-k;
    if(disc<0.0)return -1.0;
    float t=-b+sqrt(disc);
    if(t<=0.0)return -1.0;
    vec3 p=o+ray*t;
    if(p.z<floorHeight())return -1.0;
    vec2 way=spireWay(size),across=vec2(way.y,-way.x);
    float hw=domeHalfWidth(size);
    return min(abs(dot(p.xy,across)),abs(dot(p.xy,way)))<hw?t:-1.0;
}
vec3 domeColor(vec3 p,vec3 o,ivec2 size) {
    vec2 way=spireWay(size),across=vec2(way.y,-way.x);
    // Which arch: the one whose plane p lies nearer. Its own across, so the
    // band's side runs the same way round the frame.
    float a=dot(p.xy,across),w=dot(p.xy,way);
    vec2 along=way,side2=across;float off=a;
    if(abs(w)<abs(a)) {along=across;side2=-way;off=-w;}
    if(dot(p.xy,along)<0.0)off=-off;   // the far foot of the arch: the same face, not mirrored
    float hw=domeHalfWidth(size),side=clamp(off/hw,-0.95,0.95);
    // The painted row at p's height, as the painting maps rise from the
    // reference eye; above its top, rows from the rib's middle repeated up the arc.
    float top=spireTexel().g*255.0,h=float(size.y);
    float rise=p.z/max(length(p.xy),1.0);
    float row=(skyHorizon()-rise*skyScale())*h;
    if(row<top+0.5) {
        float atTop=atan((skyHorizon()-(top+0.5)/h)/skyScale());
        float up=(atan(rise)-atTop)/radPerColumn(size);   // texels of arc past the painting's top
        float from=top+(h-top)*0.35,span=min(32.0,(h-top)*0.3);
        float m=mod(up,2.0*span);
        row=from+(m<span?m:2.0*span-m);   // to and fro: no seam where the band starts over
    }
    row=clamp(row,top+0.5,h-0.5);
    vec2 run=spireRun(int(row),size);
    float middle=(run.x+run.y+1.0)*0.5,width=(run.y-run.x+1.0)*0.5;
    float column=spireTexel().b*255.0+middle+side*width;
    vec3 color=layerColor(texelFetch(layers,ivec2(wrapColumn(int(floor(column)),size.x),int(row)),0).b);
    // Round across: the sphere's inward face turned toward the side.
    vec3 inward=normalize(domeMiddle()-p),n=normalize(inward*sqrt(1.0-side*side)+vec3(side2*sign(dot(p.xy,along)+1e-6),0.0)*side);
    vec3 s=sunDir();
    float sun=saturate(dot(n,s))*sunOn(),sky=0.6+0.2*n.z;   // seen from below, its underside, lit by what the floor sends back
    color*=sky+0.9*sun*c.sun.rgb;
    float dust=1.0-exp(-length(p-o)/(3.0*c.skyShape.x));
    return mix(color,hazeColor(size),0.5*dust);
}
