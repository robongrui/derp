// The baked light's rgb as its 8 bits keep it (scene3d/light_bytes.h): codes 0..223 hold 0..2 on a
// square root, so a deep room's faint light is not rounded away; 224..255 hold 2..32 on a log
// scale (four stops), so the wall beside a flame keeps its bright patch. n as the texture reads it
// (0..1). The two pieces meet at 223 = 2. linear: the dev tools' DERP_LINEARLIGHT, the bytes as
// they were (0..2). A filtered read blends the stored codes, a hair darker than the light's blend
// between a bright texel and a dark one; the light is texel snapped, so it does not show.
vec3 lightFromStored(vec3 n,bool linear) {
    if(linear) return n*2.0;
    vec3 code=n*255.0,root=code/223.0;
    return mix(2.0*exp2((code-223.0)*0.125),2.0*root*root,lessThanEqual(code,vec3(223.0)));
}
