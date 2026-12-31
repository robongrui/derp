/* How the baked light's rgb is kept in its 8 bits (lamp light and bounce, floors, ceilings and the
   wall atlas; Classic and Whole level alike): light 0..32 in two pieces that meet at 2.
   Codes 0..223 hold 0..2 on a square root, n = 223*sqrt(v/2), read back as 2*(n/223)^2
   (PLAN-light-range.md step 2). Linear over 0..2, one step was 0.008 and a deep room's light
   rounded to nothing before the eye could open on it; on the root the step just above black is
   0.00004 and at full light under 1% of the value.
   Codes 224..255 hold 2..32 on a log scale, four stops in 32 codes, read back as 2*2^((n-223)/8),
   written n = 223 + round(8*log2(v/2)); each code is 9% above the one before. A flame with a
   flame-sized core (Hexen's candela flames, bake_lights.cpp) lights the wall beside it with 5 to
   15 times what the root's 2 held, and clipped at 2 a torch had no bright patch of its own.
   The two pieces join at 223 = 2 exactly (224 is 2.18), so the code rises with the light all
   the way. Below 2 the root has 223 steps where it had 255: about 14% coarser, nothing else.
   lightBytesTop is the most a texel takes: 32 with whole-level lighting, 2 with Classic (its
   headroom curve was made for that), set by the bake; a caller may ask for less (the bounce).
   Every sum, difference and blend is made on the light, never on the bytes: read with
   lightFromByte, write with lightToByte. The alpha channels keep their own meanings.
   light_bytes.glsl (world/bake.glsl, compute/bounce_gather.comp) decodes the same.
   DERP_LINEARLIGHT=1 (dev tools) keeps the bytes linear over 0..2 as before, to compare. */
#ifndef DOOM_SCENE3D_LIGHT_BYTES_H
#define DOOM_SCENE3D_LIGHT_BYTES_H
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdint>
#include <cstdlib>

namespace doom3d {
inline bool linearLightBytes() {
#ifdef DOOM_DEVTOOLS
    static const bool linear=[] {const char *v=getenv("DERP_LINEARLIGHT");return v&&*v&&*v!='0';}();
    return linear;
#else
    return false;
#endif
}
constexpr int lightByteKnee=223;        // the code that holds 2, the root's top and the log's foot
constexpr float lightByteStops=8;        // log codes a doubling (4 stops over the last 32 codes)
constexpr float lightBytesMost=32;       // what code 255 holds
inline float lightBytesTop=lightBytesMost;   // the most a texel is given: 2 with Classic (bake_lights.cpp)
// By table: every ray of the bounce that lands reads three.
inline const float *lightByteTable() {
    static const std::array<float,256> table=[] {
        std::array<float,256> t{};
        for(int n=0;n<256;++n) {
            if(linearLightBytes())t[n]=n/255.0f*2;
            else if(n<=lightByteKnee) {float r=n/(float)lightByteKnee;t[n]=2*r*r;}
            else t[n]=2*std::exp2((n-lightByteKnee)/lightByteStops);
        }
        return t;
    }();
    return table.data();
}
inline float lightFromByte(uint8_t n) {return lightByteTable()[n];}
inline void lightFromBytes(const uint8_t *n,float out[3]) {const float *t=lightByteTable();for(int c=0;c<3;++c)out[c]=t[n[c]];}
inline uint8_t lightToByte(float v,float top=lightBytesTop) {
    if(linearLightBytes())return (uint8_t)std::lround(std::clamp(v,0.0f,2.0f)*0.5f*255);
    v=std::clamp(v,0.0f,std::min(top,lightBytesMost));
    if(v<=2)return (uint8_t)std::lround(std::sqrt(v*0.5f)*lightByteKnee);
    return (uint8_t)std::min<long>(255,lightByteKnee+std::lround(lightByteStops*std::log2(v*0.5f)));
}
inline void lightToBytes(const float v[3],uint8_t *out,float top=lightBytesTop) {for(int c=0;c<3;++c)out[c]=lightToByte(v[c],top);}
// The stored light plus delta (a lamp's change; may be negative), in place.
inline void addLightBytes(uint8_t *n,const float delta[3]) {for(int c=0;c<3;++c)n[c]=lightToByte(lightFromByte(n[c])+delta[c]);}
// The stored light times by, in place; and its luminance.
inline void scaleLightBytes(uint8_t *n,float by) {for(int c=0;c<3;++c)n[c]=lightToByte(lightFromByte(n[c])*by);}
inline float lightBytesLuma(const uint8_t *n) {const float *t=lightByteTable();return 0.299f*t[n[0]]+0.587f*t[n[1]]+0.114f*t[n[2]];}
} // namespace doom3d
#endif
