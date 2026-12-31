/* F4's cached sky (settings.skyCache; the real-time sky stays the standard):
   the sky's costly part, everything up to its god rays, painted into a small
   cube a face at a time instead of per screen pixel per frame. sky.frag then
   only looks it up and lays over it what has to stay live: the weather's far
   sheets, the flashlight, fog, the eye's exposure.

   A face a tic, the ones the eye can see first: clouds step along at a few
   updates a second, which is what makes it look less perfect as well as cost
   less. The eye's place goes in with each face; the towers stand so far off
   that faces painted a few tics apart still meet.

   The liquid mirror keeps a smaller cube of its own the same way, while the
   water reflects: the plain painting it drew before showed clouds, ridges
   and a spire the live sky no longer has, framed at another horizon. */
#include "internal.h"

extern "C" int gametic;

namespace gpu3d {
namespace {
// The rule for what a face holds: its axis and where its s and t run.
struct Face { float forward[3],s[3],t[3]; };
const Face faces[6]={{{1,0,0},{0,0,-1},{0,-1,0}},{{-1,0,0},{0,0,1},{0,-1,0}},{{0,1,0},{1,0,0},{0,0,1}},
                     {{0,-1,0},{1,0,0},{0,0,-1}},{{0,0,1},{1,0,0},{0,-1,0}},{{0,0,-1},{-1,0,0},{0,-1,0}}};
// What changes the sky all at once: a new level, sky, hour or weather. What
// drifts (cloud, a fading sun) comes along with the faces.
struct Key { const void *images[3];float place[3],cloud[4],sun[3],kind,night,shower; bool operator==(const Key &o) const {return !memcmp(this,&o,sizeof(Key));} };
struct Cube {
    SDL_GPUTexture *texture=nullptr;
    int size=0,paintedTic[6]={},lastTic=-1;
    float lastEye[3]={};
    Key lastKey={};
};
Cube shown,   // F4's cached sky, for the main view
     mirrored;   // the liquid mirror's
// The mirror's faces: the reflection is drawn at half the view or less and
// wobbles, so a face of 256 (about a third of a degree a texel) is plenty.
const int mirrorSize=256;
Key keyOf(const Uniforms &c) {
    Key k={};
    k.images[0]=gpu(doom3d::skyLayersImage());k.images[1]=gpu(doom3d::skyLayerLight());k.images[2]=gpu(doom3d::skyCloudField());
    for(int i=0;i<3;++i)k.place[i]=c.skyLayers[i];
    for(int i=0;i<4;++i)k.cloud[i]=c.skyCloud[i];
    k.sun[0]=c.fx2[2];k.sun[1]=c.outdoor[3];k.sun[2]=c.skyWind[3];k.kind=c.weather[3];k.night=c.skyState[1];k.shower=c.skyState[3];
    return k;
}
void paintFace(SDL_GPUCommandBuffer *render,Cube &cube,const Uniforms &camera,int face) {
    const Face &f=faces[face];
    Uniforms view=camera;
    for(int i=0;i<3;++i) {view.forward[i]=f.forward[i];view.right[i]=f.s[i];view.up[i]=-f.t[i];}
    view.projection[0]=view.projection[1]=1;
    SDL_GPUColorTargetInfo color={};
    color.texture=cube.texture;color.layer_or_depth_plane=(Uint32)face;
    color.load_op=SDL_GPU_LOADOP_DONT_CARE;color.store_op=SDL_GPU_STOREOP_STORE;
    SDL_GPURenderPass *pass=SDL_BeginGPURenderPass(render,&color,1,nullptr);
    SDL_BindGPUGraphicsPipeline(pass,skyBakePipeline);
    SDL_GPUTextureSamplerBinding images[6];skyImages(images);
    SDL_BindGPUFragmentSamplers(pass,0,images,6);
    pushWorldUniforms(render,view);
    SDL_DrawGPUPrimitives(pass,3,1,0,0);
    SDL_EndGPURenderPass(pass);
    cube.paintedTic[face]=gametic;
}
// The face that has waited longest, what the eye can see counting for more
// and the void under the map hardly at all. (The mirror sees what the eye
// sees turned over: it waits on the same score with up and down swapped.)
int nextFace(const Cube &cube,const Uniforms &camera,bool mirror) {
    int best=0;float most=-1;
    for(int i=0;i<6;++i) {
        const float *a=faces[i].forward;
        float seen=a[0]*camera.forward[0]+a[1]*camera.forward[1]+(mirror?-a[2]:a[2])*camera.forward[2];
        float score=(float)(gametic-cube.paintedTic[i]+1)*(seen>-0.2f?4.0f:1.0f)*(i==5?0.25f:1.0f);
        if(score>most){most=score;best=i;}
    }
    return best;
}
void releaseCube(Cube &cube) {release(cube.texture);cube.size=0;cube.lastTic=-1;}
// The cube brought up to date for this tic: all six faces when it is new or
// the sky changed at once, else the one that waited longest. Painted: this
// frame drew a face. False when there is no cube to be had.
bool paint(SDL_GPUCommandBuffer *render,Cube &cube,const Uniforms &camera,int size,bool mirror,bool &painted) {
    painted=false;
    bool all=cube.lastTic<0;
    if(size!=cube.size) {
        releaseCube(cube);
        cube.texture=createTexture(SDL_GPU_TEXTUREFORMAT_R16G16B16A16_FLOAT,size,size,SDL_GPU_TEXTUREUSAGE_COLOR_TARGET|SDL_GPU_TEXTUREUSAGE_SAMPLER,
                                   SDL_GPU_SAMPLECOUNT_1,SDL_GPU_TEXTURETYPE_CUBE,6);
        if(!cube.texture)return false;   // the real-time sky goes on
        cube.size=size;all=true;
    }
    Key key=keyOf(camera);
    if(!(key==cube.lastKey))all=true;
    cube.lastKey=key;
    float moved=0;
    for(int i=0;i<3;++i)moved+=(camera.eye[i]-cube.lastEye[i])*(camera.eye[i]-cube.lastEye[i]);
    if(moved>256*256)all=true;   // a teleport: the towers shift at once, not face by face
    for(int i=0;i<3;++i)cube.lastEye[i]=camera.eye[i];
    painted=all||gametic!=cube.lastTic;
    if(all)for(int i=0;i<6;++i)paintFace(render,cube,camera,i);
    else if(gametic!=cube.lastTic)paintFace(render,cube,camera,nextFace(cube,camera,mirror));
    cube.lastTic=gametic;
    return true;
}
} // namespace

bool skyCacheOn(const Uniforms &camera) {return settings.skyCache&&camera.skyLayers[3]>0&&shown.texture;}
SDL_GPUTextureSamplerBinding skyCacheImage() {return {shown.texture,settings.skyCache==2?nearestClamp:linearClamp};}

bool drawSkyCache(SDL_GPUCommandBuffer *render,const Uniforms &camera) {
    if(!settings.skyCache||camera.skyLayers[3]<=0||!worldPending||!skyBakePipeline) {shown.lastTic=-1;return false;}
    int size=settings.skyCache==2?320:640;   // chunky: about DOOM's own pixels at its field of view
    bool painted;
    return paint(render,shown,camera,size,false,painted)&&painted;
}
// Called by the liquid mirror alone, each frame it draws. Away from the
// water for over a second, the cube is stale: the next reflection paints it whole.
bool drawMirrorSky(SDL_GPUCommandBuffer *render,const Uniforms &camera) {
    if(camera.skyLayers[3]<=0||!skyBakePipeline||!reflectSkyCachedPipeline||!reflectSkyCachedSurfacePipeline) {mirrored.lastTic=-1;return false;}
    if(mirrored.lastTic>=0&&gametic-mirrored.lastTic>35)mirrored.lastTic=-1;
    bool painted;
    return paint(render,mirrored,camera,mirrorSize,true,painted);
}
SDL_GPUTextureSamplerBinding mirrorSkyImage() {return {mirrored.texture,linearClamp};}
void releaseSkyCache() {releaseCube(shown);releaseCube(mirrored);}
} // namespace gpu3d
