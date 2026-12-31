/* The sky as whole-level lighting's bounce gathers it (PLAN-overcast.md step 3). Under an overcast
   sky a place is as bright as the share of the sky it sees (Langer and Zucker, "Shape-from-shading
   on a cloudy day", JOSA A 1994), and that sky is not even: the CIE standard overcast sky is three
   times as bright overhead as at the horizon, L = Lz(1+2cos theta)/3, so floors and tops take more
   of it than walls. With the sun up the dome stays even (a clear sky is not brightest overhead);
   the weather's overcast blends between the two. The weighting itself is overcastWeight
   (bounce_inputs.h), and bounce_gather.comp's twin of it. */
#include "internal.h"
#include "bounce_inputs.h"

namespace doom3d {
bool bounceOvercastOff() {
#ifdef DOOM_DEVTOOLS
    static const bool off=[] {const char *v=getenv("DERP_OVERCAST");return v&&*v=='0';}();
    return off;
#else
    return false;
#endif
}
SkyLast bounceSkyLast() {
#ifdef DOOM_DEVTOOLS
    static const SkyLast last=[]()->SkyLast {
        const char *v=getenv("DERP_SKYLAST");
        return !v?skyLastDay:!strcmp(v,"gain")?skyLastGain:!strcmp(v,"cap")?skyLastCap:skyLastDay;
    }();
    return last;
#else
    return skyLastDay;
#endif
}
float bounceOvercast(bool sunUp) {
    if(bounceOvercastOff())return 0;
    return sunUp?std::clamp(overcast(),0.0f,1.0f):1.0f;
}
} // namespace doom3d
