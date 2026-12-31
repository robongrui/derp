// F4 "Dark rooms stay readable" (c.skySpace.w: g, 0 off; exposure.cpp's lightCurveGamma; PLAN-light-range.md
// step 6). The whole-level solve gives shares of real light, and real light shown on a screen is the
// paint times the light to the power 1/g. Multiplied in as it stands, a room at a fiftieth of the
// yard's light was drawn at a fiftieth of its value. By the luminance, the hue kept (per channel a
// coloured lamp paled toward grey). Exposed first, and handed back in the light's own units so the
// exposure and the tone curve after it go on as before: light 1 at exposure 1 is the paint as it is.
// Shared by world.frag, glass.frag, mist.frag and flat.frag's particles.
// (c.skySpace.w carries 10 more with eye adaptation's longer shoulder: common.glsl's EYE_LONG_ON.)
float curveGamma() {return mod(c.skySpace.w,10.0);}
bool lightCurveOn() {return curveGamma()>0.0&&c.bake.x>1.5&&c.effects.z==0.0;}
vec3 lightCurve(vec3 light,float exposure) {
    vec3 e=max(light,vec3(0))*exposure;
    float y=dot(e,vec3(0.299,0.587,0.114));
    if(y<=1e-6) return vec3(0);
    return e*(pow(y,1.0/curveGamma())/y)/max(exposure,1e-4);
}
float lightCurve(float light,float exposure) {
    float e=max(light,0.0)*exposure;
    return e<=1e-6?0.0:pow(e,1.0/curveGamma())/max(exposure,1e-4);
}
// The share of the light a shadow leaves, as shown under the curve.
vec3 shownShare(vec3 share) {return lightCurveOn()?pow(max(share,vec3(0)),vec3(1.0/curveGamma())):share;}
