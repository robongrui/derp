/* How much light a surface gives back to whole-level lighting's bounce (PLAN-overcast.md step 2).
   It was the texture's mean as shown on screen, lightened by surfaceReturn: grey stone shown at
   0.30 returned 0.45 and pale stone at 0.50 returned 0.75, and since light bounced between them
   gains 1/(1-rho), the pale stone lit itself four times up against the grey's two. The palette's
   colours are on a display curve; light adds up in linear light, where that grey is 0.07 and that
   pale stone 0.22, about what real stone returns. So the mean is taken in linear light, and
   surfaceReturn multiplies that: pale and dark keep their true ratio, and the setting still sets
   how much a room gets back from its walls. */
#include "internal.h"
#include "bounce_inputs.h"

namespace doom3d {
namespace {
// A palette byte in linear light.
const float *linearTable() {
    static const std::array<float,256> table=[] {
        std::array<float,256> t{};
        for(int n=0;n<256;++n)t[n]=std::pow(n/255.0f,2.2f);
        return t;
    }();
    return table.data();
}
}
const std::array<float,3> &linearAverageColor(Image &image) {
    if(image.linearised)return image.linearAverage;
    const byte *palette=playpal();
    const float *linear=linearTable();
    double sum[3]={},count=0;
    for(size_t i=0;i+1<image.pixels.size();i+=2) if(image.pixels[i+1]) {
        for(int c=0;c<3;++c)sum[c]+=linear[palette[image.pixels[i]*3+c]];
        ++count;
    }
    // A picture with no opaque texel: mid grey, as averageColor gives it.
    for(int c=0;c<3;++c)image.linearAverage[c]=count?(float)(sum[c]/count):std::pow(0.5f,2.2f);
    image.linearised=true;return image.linearAverage;
}
std::array<float,3> linearColor(const std::array<float,3> &shown) {
    return {std::pow(std::max(shown[0],0.0f),2.2f),std::pow(std::max(shown[1],0.0f),2.2f),std::pow(std::max(shown[2],0.0f),2.2f)};
}
void bounceReturn(std::array<float,3> &albedo,float surfaceReturn) {
    float peak=std::max({albedo[0],albedo[1],albedo[2],1e-4f}),scale=std::min(surfaceReturn,bounceReturnCap/peak);
    for(float &c:albedo)c*=scale;
}
float bounceSurfaceReturn() {
#ifdef DOOM_DEVTOOLS
    if(const char *v=getenv("DERP_SURFACERETURN"))return std::clamp((float)atof(v),0.25f,16.0f);
#endif
    return settings.surfaceReturn;
}
// As drawn: the game's choice (Game_BounceAsDrawn, DOOM), or the dev switch DERP_ALBEDO=display
// (=linear forces linear light in DOOM too).
bool bounceAlbedoDisplay() {
#ifdef DOOM_DEVTOOLS
    static const int forced=[] {const char *v=getenv("DERP_ALBEDO");return !v?-1:!strcmp(v,"display")?1:!strcmp(v,"linear")?0:-1;}();
    if(forced>=0)return forced==1;
#endif
    return Game_BounceAsDrawn()!=0;
}
} // namespace doom3d
