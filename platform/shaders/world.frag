#version 450
#extension GL_GOOGLE_include_directive : require
// World and sprite shading; OPAQUE enables early depth for full-coverage
// textures. Masked walls (bars, fences) are drawn twice: COVERAGE writes
// depth where they cover, without light, then CUTOUT shades with early depth
// against it, so only the frontmost layer pays for lighting. CORE is COVERAGE
// for the texels that cover wholly, drawn before the opaque world: what lies
// behind a bar is then not shaded at all (through a grate the world was
// shaded in full and the grate over it). Their soft edges wait for COVERAGE,
// after the world and the sky they blend over.
// Surface classes of the opaque world (PLAN-metal-shader-split.md): PLAIN leaves out what only
// some textures need (screen glass and LED readouts, stained glass, liquid pools with their
// ripples, mirrors and ice, blood decals), CLEAR_AIR what only weather and fog banks need
// (per frame, beside the shapes), QUIET what only lit triangles and shores need, and WALLS or
// FLATS the other shape's code (in main).
// The CPU picks the variant per batch (gpu3d/draw.cpp drawOpaque); the full OPAQUE shader takes
// everything else. A new effect that only some surfaces need goes behind
// one of these, and its class's test in opaqueVariant.
#if defined(OPAQUE)&&defined(PLAIN)
#define HAS_SCREENS false
#define HAS_LIQUID false
#define HAS_BLOOD false
#else
#define HAS_SCREENS true
#define HAS_LIQUID true
#define HAS_BLOOD true
#endif
#if defined(OPAQUE)&&defined(CLEAR_AIR)
#define HAS_AIR false
#else
#define HAS_AIR true
#endif
// QUIET: triangles no dynamic light reaches (vLightMask zero) and lying far from any liquid, so
// the caustics, damp shores and glowing edges find nothing there (drawOpaque's quiet ranges).
#if defined(OPAQUE)&&defined(QUIET)
#define HAS_SHORE false
#define HAS_DYNAMIC false
#else
#define HAS_SHORE true
#define HAS_DYNAMIC true
#endif
#if defined(OPAQUE)||defined(CUTOUT)
layout(early_fragment_tests) in;
#elif !defined(COVERAGE)&&!defined(OVERLAY)
// Sprites write depth only to pull soft ones toward the eye (MODE_SOFT), never
// away: saying so keeps the early depth test, so a sprite behind a wall isn't lit.
layout(depth_less) out float gl_FragDepth;
#endif
#include "common.glsl"
layout(set=2,binding=0) uniform sampler2D image;
layout(set=2,binding=1) uniform sampler2D palette;
layout(set=2,binding=2) uniform sampler2D nextImage;
// RGBA16 cells as UNORM: SDL_gpu cannot sample integer formats.
layout(set=2,binding=3) uniform sampler2D seams;
layout(set=2,binding=4) uniform sampler2D contact;
layout(set=2,binding=5) uniform sampler2D reflection;
layout(set=2,binding=6) uniform sampler3D paletteLUT;
// Baked lighting: walls in an atlas (rgb light at half scale, a sun; bounce in
// the right half), and four map-space layers stacked in rows: floor light,
// ceiling light, floor bounce, ceiling bounce (rgb at half scale).
layout(set=2,binding=7) uniform sampler2D wallBake;
layout(set=2,binding=8) uniform sampler2D flatLight;
// Caustics: map cells near liquids hold the liquid's tint and a proximity;
// the pattern (R8, 64x64) comes from the level's main liquid flat.
layout(set=2,binding=9) uniform sampler2D causticMap;
layout(set=2,binding=10) uniform sampler2D causticPattern;
// Bake-only lights: where static light comes from (see encodeDirection in
// scene3d/bake_lights.cpp), walls at the wall bake's light coordinates, floors then
// ceilings in map space.
layout(set=2,binding=11) uniform sampler2D wallDirection;
layout(set=2,binding=12) uniform sampler2D flatDirection;
// Monitor glass (platform/screen_glass.h): texture alpha below 255 marks
// glass; this holds, per glass texel, its x and y from its screen's top-left
// texel, then the screen's width and height.
layout(set=2,binding=13) uniform sampler2D glassFrame;
// Shorelines (buildShore in scene3d/caustics.cpp): signed distance to the nearest
// liquid edge in r (sampled linearly), that edge's liquid sector and tint.
layout(set=2,binding=14) uniform sampler2D shore;
// Bump relief of walls and flats (withRelief in scene3d/images.cpp): slope along u
// and v in rg (0.5 level), grain in b; level elsewhere. Tiled flats are 16-bit
// with each texel's tile in a (tiles.glsl); 1.0 there means none.
layout(set=2,binding=15) uniform sampler2D relief;
// Storage buffers follow the samplers in SPIR-V but the four uniform blocks in
// SDL_gpu's Metal layout; METAL selects the second numbering.
#ifdef METAL
#define BLOCKER_BINDING 4
#define SECTOR_BINDING 5
#else
#define BLOCKER_BINDING 16
#define SECTOR_BINDING 17
#endif
// Each light's blockers and per-direction slices (buildLightWords in scene3d/lights.cpp).
layout(std430,set=2,binding=BLOCKER_BINDING) readonly buffer Blockers { uvec4 lightWords[]; };
layout(std430,set=2,binding=SECTOR_BINDING) readonly buffer Sectors { vec4 sectorInfo[]; };
layout(std140,set=3,binding=0) uniform Camera CAMERA_BLOCK c;
layout(std140,set=3,binding=1) uniform Lights FLASH_BLOCK;
layout(std140,set=3,binding=2) uniform Fog FOG_BLOCK;
// blend: the crossfade toward the animation's next frame. weaponProbe, for
// the relit weapon only: what it sees ahead, behind, right, left, up and
// down in the view's frame (rgb; w: the underglow from a glowing liquid below;
// weaponProbe in scene3d/weapon.cpp).
// frameMean, cycleMean: a liquid flat's average color at this crossfade and
// over its whole animation; cycleMean.a is the contrast it keeps far away,
// 0 for everything that is not a liquid (surfaceBinding in scene3d/scene.cpp).
// frameMean.a is 1 on ice floors (iceFlat): deep grooves, glassy shine;
// worn plates add 16 to it (wornPlate in scene3d/scene.cpp), metal 32
// (metalSurface).
layout(std140,set=3,binding=3) uniform Blend { float blend; vec4 weaponProbe[6]; vec4 frameMean; vec4 cycleMean; vec4 ripple; vec4 rippleShape; };
// ripple, rippleShape: a liquid's shore ripples (world/shore.glsl's shoreRipple), zero for none.
layout(location=0) out vec4 outColor;
#define BLOCKERS
#include "indexed.glsl"
#include "lighting.glsl"
#include "wind.glsl"
#include "whiteout.glsl"
#include "beam_air.glsl"
#include "fog_bank.glsl"

// The parts of the shading main() runs, by topic.
#include "world/tiles.glsl"
#include "world/flow.glsl"
#include "world/brick_wear.glsl"
#include "world/surface.glsl"
#include "world/glass.glsl"
#include "light_bytes.glsl"
#include "light_curve.glsl"
#include "world/bake.glsl"
#include "world/sector_light.glsl"
#include "world/caustics.glsl"
#include "world/sea_caustics.glsl"
#include "world/shore.glsl"
#include "world/wear.glsl"
#include "world/water_ice.glsl"
#include "world/settled.glsl"
#include "world/weapon.glsl"
#include "world/mirror.glsl"
#include "world/fog_march.glsl"
#include "world/open_air.glsl"
// The classic flashlight's light, gathered apart from pulse (classicBeam).
vec3 beamLight=vec3(0);
// How squarely a detail sprite's silhouette normal faces the eye, for the
// hero light (billboardLight sets it; flat sprites face it fully).
float spriteFacing=1.0;
// What dynamic lights add to walls and flats on top of the static light, for
// the saturation lift and highlight rolloff.
vec3 addedLight=vec3(0);
// How much of addedLight the illumination keeps under its cap (2.2 a channel). A bright warm
// room is near the cap in red already: a shot's light got only partly in there, and the
// rolloff, taking the whole of it back out, put red below where it stood before the shot.
vec3 addedShown=vec3(0);
// The part of addedLight that rolls off (flashRollsOff: the flashlight's). Under the tone curve
// (Whole level lighting) that alone does: a shot's light in a bright room went through the
// rolloff before the exposure and then the curve's shoulder after it, and the first took all
// of it on texels already near 1, so guns stopped flashing in bright rooms. Without the curve
// everything rolls off, as before.
vec3 rolledLight=vec3(0);
bool rollsOff(uint i) {return ((i<32u?flashRollsOff0>>i:flashRollsOff1>>(i-32u))&1u)!=0u;}
// The light a shadow volume's redraw takes away (c.shadowSkip.y): the baked lamp's part of the
// static light (surface_light.glsl) or the sun's part of the level.
vec3 shadowRemoved=vec3(0);
// What the baked lamps and their bounce add to walls and flats, for the
// saturation lift alone.
vec3 lampLight=vec3(0);
// A worn plate's grime at this texel (plateGrime), -1 on everything else.
float plateWear=-1.0;
// How much snow lies on this texel (world/wear.glsl): it smooths the bump and takes the gloss.
float snowWear=0.0;
// Water frozen in the cold here (world/water_ice.glsl's band, -1 none).
float coldIce=-1.0;
#include "world/blood_material.glsl"
#include "world/sprite_light.glsl"
#include "world/pickup_glint.glsl"
#include "world/surface_light.glsl"
void main() {
#ifdef OPAQUE
    // The opaque world never draws a sprite (opaqueBatch in gpu3d/draw.cpp; the weapon, wounds
    // and wet sprites are sprites too): a constant here, so their code is left out of this
    // variant, and the registers it held with it (PLAN-metal-shader-split.md).
    const bool sprite=false;
#else
    bool sprite=(vMode&MODE_SPRITE)!=0u;
#endif
    bool wound=sprite&&(vMode&MODE_WOUND)!=0u;
    vec3 dp1=dFdx(vWorld),dp2=dFdy(vWorld);vec2 duv1=dFdx(vUV),duv2=dFdy(vUV);
    float footprint=max(length(duv1),length(duv2));
    // Mip level from the shorter axis, allowing 2:1 stretch along the longer
    // one so floors at grazing angles stay sharper.
    vec2 texelPixel=abs(duv1)+abs(duv2);
    float lod=log2(max(min(length(duv1),length(duv2)),footprint*0.5));
    // Map surfaces are planar, so screen derivatives give the exact face
    // normal; orient it toward the eye because either side may be drawn.
    vec3 normal=normalize(cross(dp1,dp2));
    if(dot(normal,c.eye.xyz-vWorld)<0.0) normal=-normal;
#if defined(OPAQUE)&&defined(WALLS)
    // Only walls (drawOpaque's batch shapes): DOOM's walls stand upright, so the normal has no
    // height, only rounding. Known to be zero here, every test on normal.z settles at compile
    // time and the flats' code leaves this variant (the opaque world 40% faster on the Mac).
    normal=normalize(vec3(normal.xy,0.0));
#elif defined(OPAQUE)&&defined(FLATS)
    // Only floors and ceilings: they lie level, facing straight up or down.
    normal=vec3(0.0,0.0,normal.z<0.0?-1.0:1.0);
#elif defined(OPAQUE)
    // The same upright and level normals the WALLS and FLATS variants know beforehand, so every
    // opaque variant draws a surface alike to the last bit (without it a few pixels a frame,
    // on a rounding step, came out one level apart).
    if(abs(normal.z)<1e-3) normal=normalize(vec3(normal.xy,0.0));
    else if(abs(normal.z)>0.999) normal=vec3(0.0,0.0,normal.z<0.0?-1.0:1.0);
#endif
    // MODE_BLOOD: blood decals. vTint carries wetness (shine), how far the
    // color has darkened while drying, and the rain on it (blood.cpp
    // rainWash): its pale step (0-4) times two plus how much is washed away.
    bool blood=HAS_BLOOD&&(vMode&MODE_BLOOD)!=0u;
    // MODE_WET_SPRITE: airborne blood and wet wounds, the same material (world/blood_material.glsl).
    bool wetSprite=sprite&&(vMode&(MODE_WET_SPRITE|MODE_RELIT))==(MODE_WET_SPRITE|MODE_RELIT)&&(vMode&MODE_SCREEN)==0u;
    uint bakeFlags=uint(c.flashlightTint.w);
    // FEATURE_GLOSSY_SCREENS: monitor glass in computer textures. Its curved CRT dome
    // shapes light highlights and an edge sheen, and like a weak lens it
    // enlarges the picture's middle slightly (edges still meet the rim).
    bool glassy=HAS_SCREENS&&!sprite&&!blood&&(bakeFlags&FEATURE_GLOSSY_SCREENS)!=0u&&c.effects.z==0.0&&isGlass(vUV);
    vec3 screenNormal=normal;vec2 screen=vec2(0),uv=vUV;
    bool dead=!sprite&&(vMode&MODE_DEAD_GLOW)!=0u;
    float crack=0.0;
    if(glassy) {
        vec2 origin,extent;screen=glassScreen(vUV,origin,extent);
        vec3 tangent,bitangent;textureFrame(normal,dp1,dp2,duv1,duv2,tangent,bitangent);
        if(dead&&(vMode&MODE_LAMP_OFF)==0u) {
            // MODE_DEAD_GLOW: a shot-out screen's glass lies broken, no
            // longer a lens: cracked into shards that each lean their own
            // way and so catch light apart. One its blinking sector only
            // switched off (MODE_LAMP_OFF) goes dark behind whole glass.
            uint shard,seed=vStatic*0x9e3779b9u^(vMode>>MODE_SECTOR_SHIFT);
            crack=glassCracks(vUV,origin,extent,seed,shard);
            uint h=tileHash(ivec2(int(shard),1),seed);
            vec2 lean=(vec2(float(h&255u),float((h>>8)&255u))/127.5-1.0)*0.2;
            screenNormal=normalize(normal+lean.x*tangent+lean.y*bitangent);
        } else {
            screenNormal=glassDome(screen,extent,normal,tangent,bitangent);
            vec2 lensed=screen*(0.88+0.12*screen*screen);
            uv=clamp(origin+(lensed*0.5+0.5)*extent,origin+0.5,origin+extent-0.5);
        }
    }
    // MODE_STAINED_GLASS: leaded stained glass, shaded like a shot-out
    // screen's broken glass. Its colored panes (the glow mask) are the
    // shards; each leans its own way (the leaded relief, withLeadedRelief)
    // and so takes its own highlights and sheen; the lead stays a matte wall.
    if(HAS_SCREENS&&!sprite&&!glassy&&(vMode&MODE_STAINED_GLASS)!=0u&&(bakeFlags&FEATURE_GLOSSY_SCREENS)!=0u&&c.effects.z==0.0&&
       maskAt(image,vUV,false)>0.0) {
        vec3 tangent,bitangent;textureFrame(normal,dp1,dp2,duv1,duv2,tangent,bitangent);
        vec2 lean=(texelFetch(relief,wrapTexel(ivec2(floor(vUV)),textureSize(relief,0)),0).rg*255.0-128.0)/127.0;
        screenNormal=normalize(normal+lean.x*tangent+lean.y*bitangent);
        glassy=true;
    }
    // FEATURE_LIVE_READOUTS: LED readouts switch their lamps (readoutCell);
    // a shot-out panel's stay dark and still.
    if(HAS_SCREENS&&!sprite&&!blood&&!glassy&&!dead&&(bakeFlags&FEATURE_LIVE_READOUTS)!=0u&&c.effects.z==0.0)
        uv=readoutCell(uv,vStatic);
    // Moving water carried along the level's flow (world/flow.glsl).
    if(flowingFloor()&&!sprite&&c.effects.z==0.0) uv=flowAlong(uv);
    vec4 color;
    if(sprite) color=indexed(image,palette,uv,c.effects.w==1.0,false);
    else color=surfaceTexture(image,uv,texelPixel,lod);
    // Animated flats and walls crossfade toward their next frame.
    if(blend>0.0) color=mix(color,surfaceTexture(nextImage,uv,texelPixel,lod),blend);
    // Moving water: the second copy along the flow, blended in as the first starts over (world/flow.glsl).
    if(flowingFloor()&&!sprite&&c.effects.z==0.0&&flowShare<0.999) {
        vec4 other=surfaceTexture(image,flowOther,texelPixel,lod);
        if(blend>0.0) other=mix(other,surfaceTexture(nextImage,flowOther,texelPixel,lod),blend);
        color=mix(other,color,flowShare);
    }
    // Big pools: with distance the liquid's artwork fades into detail on a
    // steady average color, its contrast kept down to cycleMean.a, so far
    // water reads as one body instead of a tiled floor and no longer pulses
    // as the frames change. Grazing views fade it sooner. poolTone varies
    // the whole body a little across calm and rough stretches.
    if(HAS_LIQUID&&!sprite&&cycleMean.a>0.0&&c.effects.z==0.0) {
        float facing=abs(normalize(c.eye.xyz-vWorld).z);
        float reach=vDistance*mix(2.5,1.0,saturate(facing*2.5));
        float detail=mix(1.0,cycleMean.a,smoothstep(192.0,1024.0,reach));
        color.rgb=max(cycleMean.rgb+(color.rgb-frameMean.rgb)*detail,vec3(0))*poolTone(vWorld.xy);
    }
    // Foam where falls land, drifting off with the water (world/flow.glsl): after the far fade,
    // which flattened it into the water's average at a grazing look a few yards off.
    if(flowingFloor()&&!sprite&&c.effects.z==0.0&&flowChurn()>0.01) color.rgb=flowFoam(color.rgb,uv,flowChurn());
    if(color.a<0.45) discard;
#ifdef CORE
    if(color.a<0.99) discard;
#endif
    // Phobos (scene3d/decompression.cpp poolIce): a pool's ice sheet, vTint how far it has
    // formed, the slime's glow left and how grey it has gone. It freezes in patches, whole
    // texels, the liquid showing through the gaps until it closes.
    bool iceSheet=HAS_LIQUID&&!sprite&&!blood&&vTint.r>0.0&&normal.z>0.5;
    // Water frozen in the cold (scene3d/water_ice.cpp, vTint.r 2): the same sheet laid over
    // it, cut texel by texel into floes, thin ice and the white sheet (world/water_ice.glsl).
    if(iceSheet&&vTint.r>1.5) {
        coldIce=waterIceBand(floor(vWorld.xy)+0.5);
        if(coldIce<0.0) discard;
    }
    else if(iceSheet&&vTint.r<1.0) {
        vec2 t=floor(vWorld.xy)+0.5;
        // Noise piles up round its middle; stretched out, the sheet closes evenly over its time
        // instead of mostly at once.
        float when=smoothstep(0.22,0.78,0.7*wearNoise(t,14.0,0x7a3c91d5u)+0.3*wearHash(ivec2(t),0x1d2e3f47u));
        if(when>vTint.r) discard;
    }
    // Blood the rain washes away goes texel by texel.
    float bloodStep=blood?floor(vTint.b*0.5+0.001):0.0,bloodPale=bloodStep*0.25,bloodWash=blood?max(vTint.b-bloodStep*2.0,0.0):0.0;
    if(bloodWash>0.0&&float(tileHash(ivec2(floor(vUV)),0x2f6b9d1eu)&255u)/255.0<bloodWash) discard;
#ifdef COVERAGE
    // Depth comes from the rasterizer, per sample like the shading pass.
    outColor=color;return;
#endif
    // Wounds keep the sprite's coverage and silhouette normals, but their
    // blood has its own palette color even over dark clothing. A thin outer
    // stain blends into the artwork; the torn rim replaces it.
    if(wound) {
        uint index=(vMode>>MODE_WOUND_PALETTE_SHIFT)&255u;
        vec3 paint=texelFetch(palette,ivec2(int(index),0),0).rgb;
        color.rgb=(vMode&MODE_WOUND_STAIN)!=0u?mix(color.rgb,paint,0.7):paint;
    }
    // Phobos (MODE_FROST_SHIFT): rime on a monster left in vacuum, the moisture on it boiled
    // off and frozen back on. Whole texels: the silhouette's edges first (normals facing
    // aside), then mottled over the rest; thin, so the paint still shows through it.
    // Under nukage rain (c.weatherTint) the same bits are its soak instead: a translucent
    // darker green running down from the top in mottled texels.
    uint frostBits=sprite&&(vMode&(MODE_SCREEN|MODE_SOFT|MODE_BLOOD))==0u?(vMode>>MODE_FROST_SHIFT)&255u:0u;
    if(frostBits>0u&&c.weatherTint.w>0.0) {
        float soak=float(frostBits)/255.0;
        ivec2 texel=ivec2(floor(uv));
        float speck=float(tileHash(texel,0x2c1b3c6du)&255u)/255.0;
        float down=saturate(uv.y/max(float(textureSize(image,0).y),1.0));
        vec3 wet=c.weatherTint.rgb*0.45*max(dot(color.rgb,vec3(0.3,0.59,0.11))*1.8,0.25);
        float coat=down*0.65+speck*0.35<soak*1.2?0.5:0.0;
        color.rgb=mix(color.rgb,wet,max(coat,0.18*soak));
    }
    else if(frostBits>0u) {
        float frost=float(frostBits)/255.0;
        ivec2 texel=ivec2(floor(uv));
        float speck=float(tileHash(texel,0x6c8e9cf5u)&255u)/255.0;
        float rim=0.5;
        if((vMode&MODE_RELIT)!=0u) rim=saturate(length(texelFetch(image,clamp(texel,ivec2(0),textureSize(image,0)-1),0).ba*2.0-1.0));
        vec3 rime=vec3(0.80,0.86,0.93)*(0.8+0.2*speck)*max(dot(color.rgb,vec3(0.3,0.59,0.11))*1.6,0.45);
        float coat=speck*0.6+(1.0-rim)*0.4<frost?0.75:0.0;
        color.rgb=mix(color.rgb,rime,max(coat,0.15*frost));
    }
    // Rained on, blood pales: its red fades toward a dull grey of its own
    // brightness, never lighter (lighter reds would read pink).
    if(blood) color.rgb=mix(color.rgb,vec3(dot(color.rgb,vec3(0.299,0.587,0.114)))*vec3(1.0,0.92,0.86),bloodPale*0.6)*vTint.g;
    // The sheet turning plain white ice as the glow dies.
    // The cold's ice: thin ice dark and clear over the still water, slush darker, floes and the
    // sheet a flat pale grey keeping only a trace of the water's pattern (by its texels'
    // brightness the sheet still read as rippling water, only paler).
    if(iceSheet&&coldIce>=0.0) color.rgb=mix(color.rgb*0.75,vec3(0.80,0.86,0.92)*(0.72+0.25*(dot(color.rgb,vec3(0.299,0.587,0.114))-0.3)),coldIce*0.9);
    else if(iceSheet) color.rgb=mix(color.rgb,vec3(0.80,0.86,0.92)*(0.55+0.6*dot(color.rgb,vec3(0.299,0.587,0.114))),vTint.b*0.8);
    // The thick rim of the glass shades the picture's edges, in light steps.
    if(glassy) color.rgb*=round((1.0-0.5*smoothstep(0.7,1.0,max(abs(screen.x),abs(screen.y))))*16.0)/16.0;
    // A dead screen shows nothing but the dark tube behind the glass, and its
    // cracks catching the light.
    if(glassy&&dead) color.rgb=mix(color.rgb*0.08,vec3(0.45),crack);
    // Map surfaces carry sector+1 above the mode flags; sprite wounds use
    // the same bits for their palette paint and never decode a sector.
    bool mapped=(vMode>>MODE_SECTOR_SHIFT)>0u&&!sprite&&c.effects.z==0.0;
    uint sector=mapped?(vMode>>MODE_SECTOR_SHIFT)-1u:0u;
    // Weather and wear (world/wear.glsl): streaks, wet ground and snow.
    Wear wear=Wear(0.0,0.0,false,0.0,0.0,0.0,0.0,0.0,false,0.0,vec2(0.0));
    if(mapped&&!blood&&!glassy&&(!HAS_LIQUID||cycleMean.a==0.0)) {
        // Which way u runs along a wall (wear.glsl's drifts): the frame's
        // sign turned by how u actually changes on screen, as the normal
        // here faces the eye whichever side the frame expects.
        vec3 uDir,vDir;textureFrame(normal,dp1,dp2,duv1,duv2,uDir,vDir);
        wallAlong=normalize(uDir.xy+vec2(1e-6,0.0));
        if(dot(wallAlong,dp1.xy)*duv1.x+dot(wallAlong,dp2.xy)*duv2.x<0.0) wallAlong=-wallAlong;
        wear=surfaceWear(vWorld-vec3(0.0,0.0,vLift),normal,vUV.x,sector,bakeFlags);snowWear=wear.snow;
    }
    // Each painted brick of a wall its own tone (world/brick_wear.glsl).
    if(mapped&&!blood&&!glassy&&(!HAS_LIQUID||cycleMean.a==0.0)&&abs(normal.z)<=0.5&&(bakeFlags&FEATURE_UNEVEN_WALLS)!=0u) color.rgb=brickTone(color.rgb,uv);
    // What lies heaped against a wall's foot (wear.glsl's drifts) is a slope
    // facing up: lit as the ground it grows from, half a unit out in front,
    // so it carries the ground's tone up the wall instead of the wall's shade.
    bool drift=wallDrift;
    SectorLit lit=sectorLighting(drift?vWorld+vec3(normal.xy*0.5,0.0):vWorld,drift?vec3(0.0,0.0,1.0):normal,mapped,sector,bakeFlags);
    float light=lit.light;
    // Worn plates (frameMean.a +16, wornPlate in scene3d/scene.cpp).
    if(mapped&&!blood&&!glassy&&(uint(round(frameMean.a))&16u)!=0u) {wear.grime=plateGrime(vUV,vWorld-vec3(0.0,0.0,vLift),normal,sector,vStatic);plateWear=wear.grime;}
    // Grounding: things resting on the floor darken over their lowest 24
    // units in colormap-like 1/16 steps; vSun holds strength and height.
    float grounding=1.0;
    if(sprite&&(vMode&MODE_GROUNDED)!=0u&&c.effects.z==0.0)
        grounding=round(mix(1.0,mix(0.72,1.0,smoothstep(0.0,24.0,vSun.y)),vSun.x)*16.0)/16.0;
    light*=grounding;
    // MODE_SCREEN|MODE_RELIT: the relit weapon (weapon.glsl).
    bool weapon=sprite&&(vMode&(MODE_SCREEN|MODE_RELIT))==(MODE_SCREEN|MODE_RELIT)&&c.effects.z==0.0;
    Weapon relit=Weapon(vec3(0),vec3(0),vec3(0),0.0,0.0,WM_AUTO,0.0,0.0);
    if(weapon) relit=weaponSurface(light);
    // Preserve the sprite's painted shading with one RGB increment for the
    // whole billboard; world surfaces evaluate colored lighting per pixel.
    // A sector's light level stands for the lamps the mapper lit it with, so
    // where static light falls, that light takes the lamps' color by their
    // share: grey under a red lamp turns red, white lamps change nothing, and
    // the tint fades out with the lamps' reach across sector edges. Bounce
    // light counts too (c.bake.w weights it), so corners the lamps reach only
    // by bounce take their color, not the flat level's grey. Sprites and the
    // weapon bring theirs from the CPU (lampTint in baked_lighting.h).
    vec3 lampTint=unpackUnorm4x8(vLampTint).rgb;
    // Not with whole-level lighting (c.bake.x 2): what is left of the level there is the room's
    // fill or, outside, the sky's light, and a pool of nukage dyed the daylight green.
    if(mapped&&c.bake.x>0.0&&c.bake.x<1.5&&c.effects.z==0.0) {
        vec3 colored=lit.baked.rgb+lit.bounce*c.bake.y*c.bake.w;float peak=max(colored.r,max(colored.g,colored.b));
        if(peak>0.0) lampTint=mix(vec3(1),colored/peak,peak/(peak+lit.shown));
        lampTint=settledLight(lampTint,snowWear);   // on snow its brightness only (world/wear.glsl)
    }
    // The tint changes the sector light's colour, not its brightness: scaled
    // to its brightest channel alone, a saturated lamp cut the channels that
    // carry the brightness (a blue screen took a fifth off the wall it
    // tinted, and the wall beside it that it missed read as lit from
    // nowhere). So it is brought back up to the untinted brightness. A pure
    // blue would need its blue nearly nine times over, a wall glowing blue:
    // a tint darker than 1/1.6 pales toward white first, as far as it takes,
    // so the brightness always holds and only the deepest hues tint less.
    float tintLight=dot(lampTint,vec3(0.299,0.587,0.114));
    if(tintLight<0.625) {lampTint=mix(lampTint,vec3(1),(0.625-tintLight)/max(1.0-tintLight,0.001));tintLight=0.625;}
    lampTint/=tintLight;
    vec3 illumination=vec3(light)*lampTint*mix(vec3(1),c.sun.rgb,lit.sunShare)*mix(vec3(1),c.fx.yzw,lit.skyShare),specular=vec3(0);
    // Under the sea what the light through the water reaches ripples (world/sea_caustics.glsl): by
    // whether the sun reaches it, not by its share of the light, which the soft light through the
    // water keeps near a tenth on open ground (the ripples rose a few percent and never showed).
    if(c.sea.x>0.0&&!sprite&&lit.sunShare>0.0)illumination*=1.0+smoothstep(0.0,0.08,lit.sunShare)*seaCaustics(vWorld,normal);
    if(c.effects.z==0.0) {
        // Sprites carry their baked light (and, without detail, their
        // dynamic light) in the tint.
        vec3 pulse=sprite?vTint*grounding:vec3(0);
        if(sprite&&(vMode&(MODE_SCREEN|MODE_RELIT))==MODE_RELIT) billboardLight(color,pulse,specular);
        if(weapon) {
            weaponLight(relit,light,pulse,specular);
            // Gold's highlights are gold, a gem's its own colour (weaponHighlightTint): the specular
            // takes the paint's hue at the same brightness.
            float tint=weaponHighlightTint(relit.material);
            if(tint>0.0) {
                vec3 hue=color.rgb/max(max(color.r,max(color.g,color.b)),0.02);
                hue/=max(dot(hue,vec3(0.299,0.587,0.114)),0.05);
                specular=mix(specular,specular*min(hue,vec3(2.5)),tint);
            }
        }
        if(!sprite) surfaceLight(lit,mapped,normal,screenNormal,glassy,blood,color,dp1,dp2,duv1,duv2,pulse,specular);
        illumination*=daylightShade;   // the sun's and sky's share on the bump detail (surface_light.glsl)
        vec3 uncapped=illumination+pulse+c.flashlightTint.rgb;
        // A skin's edges turning from the eye go warm, not grey (light through the skin; weaponSurface).
        if(weapon&&relit.warm>0.0) uncapped*=round(mix(vec3(1.0),vec3(1.0,0.8,0.66),relit.warm)*16.0)/16.0;
        illumination=clamp(uncapped,vec3(0),vec3(2.2));
        addedShown=illumination-clamp(uncapped-addedLight,vec3(0),vec3(2.2));
        // A sprite in the redraw of what stands in a light's shadow volumes (c.shadowSkip.w): only
        // what is lit by its silhouette normals (a monster, a corpse, a barrel), nothing that glows
        // by itself, dissolves or is a spectre's fuzz. In a dynamic light's it is drawn again
        // without that light (lightFalloff) and goes on below. In the baked light's it writes the
        // share of its light that is left, as a surface does: the baked tint's directed part gone
        // (as one-sided as the light is where the thing stands, vStatic's alpha), a third kept at
        // the least. Its wounds are left out there (drawn over the same texels, they would darken
        // them twice). The sun's share is not known apart on a sprite: it keeps the sun.
        if(sprite&&c.shadowSkip.w>0.0) {
            if((vMode&(MODE_RELIT|MODE_SCREEN|MODE_SOFT|MODE_FUZZ))!=MODE_RELIT) discard;
            if(c.shadowSkip.y>1.5) {
                if(wound||(c.shadowSkip.y>2.5&&c.shadowSkip.y<3.5)||c.bake.z<=0.0||vStatic==0u) discard;
                vec3 gone=vTint*grounding*unpackUnorm4x8(vStatic).a*(c.shadowSkip.y>3.5?0.33:0.8);
                vec3 left=clamp((illumination-gone)/max(illumination,vec3(1e-3)),vec3(0.33),vec3(1));
#if !defined(OPAQUE)&&!defined(CUTOUT)&&!defined(COVERAGE)&&!defined(OVERLAY)
                gl_FragDepth=gl_FragCoord.z;
#endif
                outColor=vec4(mix(vec3(1),shownShare(left),color.a),1.0);return;
            }
        }
        // In a baked lamp's or the sun's shadow volume: only the share of the light that is left.
        if(c.shadowSkip.y>1.5&&!sprite) {
            if(c.shadowSkip.y>2.5&&c.shadowSkip.y<3.5) shadowRemoved=vec3(light)*lampTint*c.sun.rgb*lit.sunShare*daylightShade;
            // (A baked light's shadow keeps a third of the light at the least: something always comes round.)
            // What gives light itself is not darkened by a shadow: a lamp's tube, a lit panel, a
            // screen show at their own glow whatever falls on them (the glow mask, as below), so
            // the share kept is reckoned on the brighter of the light and the glow, before and after.
            float glow=0.0;
            if(c.materials.x>0.0&&!dead) {
                vec2 at=c.effects.x==2.0?sharpen(uv,texelPixel+c.texFilter.x):uv;
                glow=maskAt(image,at,c.effects.x>0.0);
                if(blend>0.0) glow=mix(glow,maskAt(nextImage,at,c.effects.x>0.0),blend);
                glow*=unpackUnorm4x8(vLampTint).a;
                if(iceSheet) glow*=vTint.g;
            }
            vec3 before=max(illumination,vec3(glow)),after=max(illumination-shadowRemoved,vec3(glow));
            outColor=vec4(shownShare(clamp(after/max(before,vec3(1e-3)),vec3(c.shadowSkip.y>2.5&&c.shadowSkip.y<3.5?0.0:0.33),vec3(1))),1.0);return;
        }
        // Like extralight, the classic beam brightens toward a little past
        // the palette's own colors and never beyond that.
        vec3 beam=beamLight*max(BEAM_CEILING-illumination,vec3(0));
        illumination+=beam;addedLight+=beam;addedShown+=beam;rolledLight+=beam;
        // F4 "Hero light" (c.farFogRange.w, its ceiling): a help in the dark,
        // not a lamp. It sits at the eye, where no shadow it cast could be
        // seen, and lifts what is near and nearly black toward a low floor in
        // the beam's 1/8 steps, judged at the texel's middle so a step follows
        // the artwork's pixels; what the room's own light lifts past the floor
        // gets nothing. Not addedLight, not the weapon: nothing takes it for a
        // light to glint or relight by.
        if(c.farFogRange.w>0.0&&(vMode&MODE_SCREEN)==0u) {
            vec2 off=floor(vUV)+0.5-vUV;
            float det=duv1.x*duv2.y-duv2.x*duv1.y;
            vec3 at=vWorld;
            if(abs(det)>1e-8) {
                vec2 s=vec2(duv2.y*off.x-duv2.x*off.y,duv1.x*off.y-duv1.y*off.x)/det;
                vec3 shift=dp1*s.x+dp2*s.y;
                if(dot(shift,shift)<64.0) at+=shift;
            }
            vec3 toEye=c.eye.xyz-at;
            float near=saturate(1.0-length(toEye)/HERO_REACH);
            float facing=sprite?spriteFacing:saturate(dot(normal,normalize(toEye)));
            float lift=beamSteps(near*(0.4+0.6*facing));
            illumination+=lift*max(vec3(c.farFogRange.w)-illumination,vec3(0));
        }
        // Blood (world/blood_material.glsl): the light on it keeps part of its hue only. While wet, the sun
        // glints on decals out under it.
        if(blood||wetSprite) illumination=bloodLight(illumination);
        // On metal the plate behind the film sends nothing back but its highlight: the blood is a
        // deeper red there, so the highlight on it stands out (surface_light.glsl, bloodUnder).
        if(blood&&bloodUnder(vTint.r)>0u) illumination*=BLOOD_FILM_BODY;
        if(blood&&bloodWetness(vTint.r)>0.0) {
            vec3 view=normalize(c.eye.xyz-vWorld);
            float coat=bloodWetness(vTint.r)*bloodFresnel(normal,view,BLOOD_DECAL_FACING);
            if(lit.sunShare>0.0) {
                vec3 toSun=vec3(cos(c.fx2.z)*cos(c.outdoor.w),sin(c.fx2.z)*cos(c.outdoor.w),sin(c.outdoor.w));
                float h=pow(saturate(dot(normal,normalize(toSun+view))),BLOOD_DECAL_SHARP);
                h=h>0.6?1.0:h>0.3?0.5:0.0;
                specular+=bloodCoat(c.sun.rgb*lit.light*lit.sunShare,color.rgb)*h*coat*0.6*saturate(dot(normal,toSun)*4.0);
            }
        }
        if(glassy) {
            // Where the pane curves away from the eye it catches the room's
            // light as a thin sheen, in brightness only, in 1/16 steps.
            float edge=pow(1.0-saturate(dot(screenNormal,normalize(c.eye.xyz-vWorld))),3.0);
            specular+=vec3(round(edge*saturate(dot(illumination,vec3(0.299,0.587,0.114)))*0.45*16.0)/16.0);
        }
        // Lying snow and sand glitter in the flashlight's beam (beam_air.glsl).
        if(mapped&&snowWear>0.5&&c.beam.w>0.0&&(c.weather.w==WEATHER_SNOW||c.weather.w==WEATHER_SAND)) specular+=beamGlitter(vWorld,normal);
    }
    // Eye adaptation: the exposure the view has settled to (the tone curve over it below).
    // The weapon's own fullbright frame (its flash, MODE_WEAPON_FLASH) is never exposed below its
    // paint: closed down for a sunlit room, the eye had halved the gun's own flash.
    float exposure=c.fx.x;
    if(sprite&&(vMode&(MODE_SCREEN|MODE_WEAPON_FLASH))==(MODE_SCREEN|MODE_WEAPON_FLASH)) exposure=max(exposure,1.0);
    // So is what a weapon's materials paint as glowing (WM_GLOW: Quietus's fire, charged mana).
    if(weapon&&relit.material==WM_GLOW) exposure=max(exposure,1.0);
    // F4 Dark rooms stay readable (light_curve.glsl): all the light summed (lamps, bounce, sun, sky, the dynamic lights),
    // then shown as real light is. What glows by itself (the emission below) is paint, not light:
    // it comes after and is not curved. realLight: the light before it, for the burn and the roll-off.
    vec3 realLight=illumination;
    bool curved=lightCurveOn();
    if(curved) illumination=lightCurve(illumination,exposure);
    vec3 airLight=illumination;   // the lit haze's light (lighting.glsl), before what glows by itself
    // FEATURE_GLOW_EDGES: walls at a glowing liquid's edge take its painted
    // strip (edgeStrip in world/shore.glsl), glowing where the strip does.
    float edgeGlow=0.0;
    if(HAS_SHORE&&mapped&&(bakeFlags&FEATURE_GLOW_EDGES)!=0u&&abs(normal.z)<=0.5) {
        vec3 paint;float amount=edgeStrip(vWorld-vec3(0.0,0.0,vLift),normal,vUV.x,paint,edgeGlow);
        color.rgb=mix(color.rgb,paint,amount);
    }
    float emission=0.0;
    // MODE_GLOWING_EYES: a monster's painted eyes shine a little past full
    // brightness whatever light falls on it.
    if(sprite&&!wound&&(vMode&MODE_GLOWING_EYES)!=0u&&c.effects.z==0.0) {
        emission=eyeGlow(image,uv);
        illumination=max(illumination,vec3(emission*1.2));
    }
    // WM_GLOW: what a weapon's materials paint as glowing shows at its paint and a little past,
    // whatever light falls on the hand (weapon_materials.cpp; the rest of the frame is relit).
    if(weapon&&relit.material==WM_GLOW) {
        emission=1.0;
        illumination=max(illumination,vec3(1.1));
    }
    // MODE_FIRING: the room lights a firing monster; its painted flash keeps
    // the fullbright Doom gave the whole frame.
    if(sprite&&!wound&&(vMode&(MODE_FIRING|MODE_SOFT|MODE_SCREEN|MODE_BLOOD))==MODE_FIRING&&c.effects.z==0.0&&firingFlash(image,uv)) {
        emission=1.0;
        illumination=max(illumination,vec3(1.0));
    }
    // MODE_LAMP_GLOW: a lamp post, a torch, a candle: the room lights it; what is painted bright on it glows.
    if(sprite&&!wound&&(vMode&(MODE_PICKUP|MODE_SOFT|MODE_SCREEN|MODE_BLOOD|MODE_LAMP_GLOW))==MODE_LAMP_GLOW&&c.effects.z==0.0) {
        emission=smoothstep(0.45,0.75,max(color.r,max(color.g,color.b)));
        illumination=max(illumination,vec3(emission));
    }
    // MODE_PICKUP: a glint now and then over the artwork's brightest texels
    // (world/pickup_glint.glsl): its core shows the paint at full and a little past.
    if(sprite&&!wound&&(vMode&(MODE_PICKUP|MODE_SOFT|MODE_SCREEN|MODE_BLOOD))==MODE_PICKUP&&c.effects.z==0.0) {
        float glint=pickupGlint(color.rgb,uv,(vMode>>MODE_PICKUP_SEED_SHIFT)&255u);
        illumination=max(illumination,vec3(glint));
        if(glint>0.75) specular+=color.rgb*0.35;
    }
    if(!sprite&&c.materials.x>0.0&&c.effects.z==0.0) {
        // The blue channel carries a mask, independent of palette/coverage.
        vec2 at=c.effects.x==2.0?sharpen(uv,texelPixel+c.texFilter.x):uv;
        emission=maskAt(image,at,c.effects.x>0.0);
        if(blend>0.0) emission=mix(emission,maskAt(nextImage,at,c.effects.x>0.0),blend);
        // MODE_DEAD_GLOW: a shot-out lamp or screen. What glowed is a dead,
        // dark tube or screen; the housing around it keeps its shading. By
        // the whole mask, before the sector's pulse below, so a dead lamp
        // in a glowing sector stays dead instead of pulsing.
        if(dead) {
            if(!glassy) color.rgb=mix(color.rgb,vec3(dot(color.rgb,vec3(0.299,0.587,0.114))*0.15),emission);
            emission=0.0;
        }
        // A glowing or fire-flickering sector's lamps fade with it (vLampTint alpha, lampGlow).
        emission*=unpackUnorm4x8(vLampTint).a;
        if(iceSheet) emission*=vTint.g;   // a frozen pool's glow dying (Phobos)
        emission=max(emission,edgeGlow);
        illumination=max(illumination,vec3(emission));
        // A shadow cannot darken what lights from within (the user): in the redraw of a dynamic
        // light's shadow (c.shadowSkip.x: the flashlight's, a shot's) a glowing texel is left as
        // it was drawn, in the light. The housing round the tube is not in the mask and takes the shadow.
        if(c.shadowSkip.x>0.0&&emission>0.35) discard;
    }
    // FEATURE_DAMP_SHORES: damp walls and banks above liquids (shoreWet), darker and
    // a little stained by the liquid; glowing texels stay dry. Round a pool freezing
    // over (Phobos) the same rim is frost instead: white, taking the texels as their
    // glow dies.
    // A wall painted as water (a waterfall: material 3 + GAME_SURFACE_LIQUID) is never damp.
    if(HAS_SHORE&&mapped&&(bakeFlags&FEATURE_DAMP_SHORES)!=0u&&normal.z>-0.5&&(uint(round(frameMean.a))&15u)!=8u) {
        vec3 stain;vec2 rimIce;
        // The texel's own color, not the filtered or mipped one, so the line keeps to whole texels.
        float texelLuma=dot(surfaceLevel(image,floor(uv)+0.5,texelPixel,0).rgb,vec3(0.299,0.587,0.114));
        vec3 uDir,vDir;textureFrame(normal,dp1,dp2,duv1,duv2,uDir,vDir);
        float damp=shoreWet(vWorld-vec3(0.0,0.0,vLift),normal,vUV.x,normalize(uDir.xy+vec2(1e-6,0)),sector,texelLuma,stain,rimIce)*(1.0-emission);
        if(damp>0.0&&rimIce.x>0.0)
            color.rgb=mix(color.rgb,vec3(0.86,0.91,0.96)*max(dot(color.rgb,vec3(0.299,0.587,0.114))*1.4,0.6),damp*0.85);
        else if(damp>0.0) color.rgb*=mix(vec3(1),vec3(0.55)*mix(vec3(1),stain,0.25),damp);
    }
    // A wall of falling water (frameMean.a: liquid + 256, scene.cpp) foams at its foot: whole
    // texels lifted toward white, densest at the waterline and thinning upward to a ragged
    // edge that wanders along the wall and breathes; the foam falls with the water, three
    // texels every three tics (waterfall_foam.cpp lays the rest on the water below).
    if(mapped&&abs(normal.z)<0.5&&(uint(round(frameMean.a))&(256u|15u))==(256u|8u)) {
        ivec2 texel=ivec2(floor(vUV));
        float above=vWorld.z+fract(vUV.y)-0.5-sectorInfo[sector].y;   // the texel's middle over its own floor
        float step=floor(c.fog.w*35.0/3.0);
        float reach=8.0+14.0*wearNoise(vec2(float(texel.x)+0.5,step*0.35),12.0,0x6f0a3c1du);
        float share=1.0-above/reach;
        if(share>0.0&&wearHash(ivec2(texel.x,texel.y-int(step)*3),0x1b873593u)<0.9*pow(share,1.3))
            color.rgb+=(vec3(1)-color.rgb)*mix(0.35,0.6,share);
    }
    color.rgb=applyWear(color.rgb,wear,emission);
    vec3 albedo=color.rgb;
    color.rgb=color.rgb*illumination;
    // Light also spills toward its own color by how saturated the texel is,
    // as the palette's ramps brighten toward white: by multiplying alone pure
    // dark blue carpet, a few percent luminance, swallowed it. Map surfaces
    // only: sprites keep their painted color and the shading of their
    // silhouette normals (billboardLight).
    float chroma=max(albedo.r,max(albedo.g,albedo.b))-dot(albedo,vec3(0.299,0.587,0.114));
    // The baked lamps and their bounce spill too, so lamp pools show on
    // saturated surfaces as on the grey floors beside them; a warm lamp
    // otherwise leaves blue carpet only its weakened blue. Only into the
    // channels the texel lacks: light it already reflects (a blue lamp on
    // blue carpet) the multiply has counted.
    vec3 lacking=1.0-albedo/max(max(albedo.r,max(albedo.g,albedo.b)),0.001);
    // Blood keeps its own pure red: spilled light would pale it to pink.
    vec3 lampSpill=c.effects.z==0.0&&!sprite&&!blood?lampLight*lacking*chroma*0.6*(1.0-emission):vec3(0);
    color.rgb+=lampSpill;
    if(c.effects.z==0.0&&!sprite&&any(greaterThan(addedLight,vec3(0)))) {
        // Dynamic light: the flashlight, shots, fireballs.
        vec3 lift=blood?vec3(0):addedLight*chroma*0.6*(1.0-emission);
        color.rgb+=lift;
        // What it adds rolls off on bright texels, as an eye or camera keeps
        // a hotspot from blowing out: a bright wall in the beam no longer
        // jumps far ahead of the dark floor beside it. Dark texels and the
        // light without it keep their values. Under the tone curve only the
        // flashlight's share rolls off (rolledLight); the rest counts as
        // the light without it.
        bool curve=c.bake.x>1.5||c.phobos.w>1.0;   // as toneCurve's day below
        vec3 share=curve?saturate(rolledLight/max(addedLight,vec3(1e-4))):vec3(1);
        vec3 without=curved?lightCurve(realLight-addedShown*share,exposure):illumination-addedShown*share;
        vec3 unlit=albedo*max(without,vec3(emission))+lampSpill+lift*(1.0-share);
        float lit=dot(color.rgb,vec3(0.299,0.587,0.114)),base=dot(unlit,vec3(0.299,0.587,0.114));
        const float knee=0.45;
        if(lit>knee&&lit>base+0.001) {
            float rolled=max(knee+(1.0-knee)*(1.0-exp(-(lit-knee)/(1.0-knee))),base);
            color.rgb=unlit+(color.rgb-unlit)*((rolled-base)/(lit-base));
        }
    }
    color.rgb+=specular;
    // The ripples are light: a texel takes them by its own colour, as from any lamp, so mortar
    // stays dark and the stone catches them (added on top, they lay the same patch over both).
    // The sprites' scale below.
    // A wall of falling water (material 8, as the damp shores skip it) is the water itself, not
    // a wall it lights.
    if(HAS_SHORE&&mapped&&(bakeFlags&FEATURE_CAUSTICS)!=0u&&(uint(round(frameMean.a))&15u)!=8u&&
       (abs(normal.z)<=0.5||(normal.z<-0.5&&(bakeFlags&FEATURE_CEILING_CAUSTICS)!=0u)))
        color.rgb+=albedo*(1.0-emission)*caustics(vWorld,normal,sector,false)*2.5;
    // FEATURE_CAUSTICS_SPRITES: things in the world (not the weapon or effect sprites)
    // near liquids catch the caustics too, in their own colors so the painted
    // shading survives; the scale matches the walls' additive light.
    if(sprite&&(bakeFlags&(FEATURE_CAUSTICS|FEATURE_CAUSTICS_SPRITES))==(FEATURE_CAUSTICS|FEATURE_CAUSTICS_SPRITES)&&(vMode&(MODE_SCREEN|MODE_SOFT))==0u&&c.effects.z==0.0)
        color.rgb+=albedo*(1.0-emission)*caustics(vWorld,normal,0u,true)*2.5;
    if(HAS_LIQUID&&(vMode&MODE_MIRROR_FLOOR)!=0u&&c.water.z>0.0&&c.effects.z==0.0) {
        if(flowingFloor()&&vTint.g<-0.5) {
            // A pool the flow moves (world/flow.glsl) mirrors where it lies calm, by the banks and in
            // slow stretches, and turns to the moving water's sheen as its stream picks up and where a
            // fall churns it.
            vec4 mirrored=color,sheen=color;
            liquidMirror(mirrored,albedo);
            flowSheen(sheen,albedo,illumination);
            float calm=(1.0-smoothstep(0.2,0.7,length(vSun)))*(1.0-flowChurn());
            color=mix(sheen,mirrored,calm);
        } else liquidMirror(color,albedo);
    }
    else if(HAS_LIQUID&&mapped&&!blood&&vTint.r<=0.0&&vTint.g<-0.5&&normal.z>0.5) flowSheen(color,albedo,illumination);
    // What hangs in the open air (a blizzard's whiteout, the outdoor haze, the
    // pall sand and ash raise) fades a point by how far the view to it runs
    // through the open air, not by where the point lies: eight points along
    // the way look at the map's cells, and those out under the sky count. A
    // window or doorway across a yard belongs to the room behind it and stood
    // sharp in the storm seen from indoors, and sprites carry no sector at all.
    // The same points gather the flashlight's beam in that air (beam_air.glsl),
    // indoors as much as there is of the open air round the eye (c.climate.w).
    float airOutside=0.0;   // the view's share through the open air, for the weather's ground fog (weatherAir)
    if(HAS_AIR&&(vMode&MODE_SCREEN)==0u&&(c.climate.z>0.0||c.haze.w>0.0||c.beamLight.w>0.0)) {
        // The open air: under the sky, or under a porch's roof (wear.glsl's sectorOpenAir).
        float way=length(vWorld-c.eye.xyz);float outside=mapped&&(sectorInfo[sector].w>0.0||sectorOpenAir(sector))?1.0:0.0,lit=0.0;
        uint yard=mapped&&sectorInfo[sector].w>0.0?sector:0xFFFFu;   // the sky the way ends in, for its enclosure
        if(c.map.z>0.0) {
            ivec2 size=textureSize(seams,0);
            float open=0.0;
            for(int i=0;i<8;++i) {
                float t=(float(i)+0.5)/8.0;
                vec2 at=mix(c.eye.xy,vWorld.xy,t);
                uint own=uint(round(texelFetch(seams,clamp(ivec2(floor((at-c.map.xy)*c.map.z)),ivec2(0),size-1),0).x*65535.0));
                bool air=own!=0xFFFFu&&(sectorInfo[own].w>0.0||sectorOpenAir(own));
                if(air) {open+=1.0;if(yard==0xFFFFu&&sectorInfo[own].w>0.0)yard=own;}
                if(c.beamLight.w>0.0) lit+=beamAir(mix(c.eye.xyz,vWorld,t))*(air?1.0:c.climate.w);
            }
            outside=open/8.0;
        }
        airOutside=outside;
        // The whiteout (whiteout.glsl): indoors as much as there is round the eye (c.climate.w).
        color.rgb=mix(color.rgb,c.haze.rgb*c.fx.x,whiteoutOver(way*(outside+(1.0-outside)*c.climate.w)));
        // Outdoor haze (c.haze, Game_Sun): far walls meet the sky's horizon colour,
        // less in an enclosed yard.
        if(c.haze.w>0.0&&yard!=0xFFFFu) {
            float open=1.0-outdoorShape(yard).x;
            color.rgb=mix(color.rgb,c.haze.rgb*c.fx.x,open*c.haze.w*0.6*(1.0-exp(-max(vDistance*outside-256.0,0.0)/1400.0)));
        }
        color.rgb+=beamGlow(way,lit/8.0);   // the beam lighting the air in front (beam_air.glsl)
    }
    if((vMode&MODE_SCREEN)==0u) {
        // The air thicker in the rooms than out under the sky, by how much of the way runs
        // through each (world/open_air.glsl).
        float open=0.0;
        if((c.air.x!=c.fog.x||c.air.z>0.0)&&(c.fog.x>0.0||c.air.x>0.0)&&c.materials.z>0.0&&c.effects.z==0.0) open=openAlong(vWorld);
        vec4 fog=fogAlong(vWorld,mix(c.fog.x,c.air.x,open));
        color.rgb=color.rgb*fog.a+fog.rgb;
        // Lit haze (lighting.glsl): the grey fogAlong laid in exchanged for the point's light in the air,
        // and out under the sky for the sky's horizon colour (c.haze, scene.cpp; c.air.z on), by the same
        // share of the way: far hills go grey, blue or hell red as their sky is.
        vec3 haze=fogHaze(c.fx.yzw);
        if(litHaze()>0.0) {
            vec3 lit=mix(litHazeColor(airLight),c.haze.rgb*c.fx.x,open*c.air.z);
            vec3 litAir=mix(haze,lit,litHaze());
            color.rgb+=(litAir-haze)*(1.0-fog.a);haze=litAir;
        }
        color.rgb+=(c.haze.rgb*c.fx.x-haze)*(1.0-fog.a)*weatherAir()*airOutside;   // the weather's air (lighting.glsl)
        // The fog weather (weather_fog.glsl), before the exposure as the scene is (toneCurve below takes
        // it once): with c.fx.x here too it was taken twice and came out darker than the sky it
        // hides, a dark veil. At the daylight's scale, as the sky draws it (sky.frag).
        // Thinner where the view and the point are both indoors: the point's side by the map's cell a
        // cell and a half toward the eye (so a wall counts as the room it faces, as fog_bank.glsl
        // finds it), the eye's by the open air round it (c.climate.w).
        float pointOpen=1.0;
        if(c.weather.w==WEATHER_FOG&&c.map.z>0.0) {
            vec2 toward=c.eye.xy-vWorld.xy,at=vWorld.xy+toward/max(length(toward),1.0)*1.5/c.map.z;
            uint own=uint(round(texelFetch(seams,clamp(ivec2(floor((at-c.map.xy)*c.map.z)),ivec2(0),textureSize(seams,0)-1),0).x*65535.0));
            pointOpen=own!=0xFFFFu&&(sectorInfo[own].w>0.0||sectorOpenAir(own))?1.0:0.0;
        }
        color.rgb=mix(c.bankColor.rgb*max(c.phobos.w,1.0),color.rgb,fogWeatherThrough(length(vWorld-c.eye.xyz),max(pointOpen,c.climate.w)));
        // The fog bank (fog_bank.glsl): the point's sector by the map's
        // cells, so sprites and particles find theirs too, taken a cell and a
        // half toward the eye so a wall finds the sector in front of it, not
        // the one behind (a window's frame, a door). A sector whose floor lies
        // above the point can't hold it (the wall under a sill): then the
        // eye's own bank. What glows cuts through.
        if(HAS_AIR&&c.bank.w>0.0) {
            vec2 toward=c.eye.xy-vWorld.xy,at=vWorld.xy+toward/max(length(toward),1.0)*1.5/max(c.map.z,1e-4);
            ivec2 cell=clamp(ivec2(floor((at-c.map.xy)*c.map.z)),ivec2(0),textureSize(seams,0)-1);
            uint own=uint(round(texelFetch(seams,cell,0).x*65535.0));
            vec3 there=c.bank.xyz;
            if(own!=0xFFFFu&&c.map.z>0.0&&vWorld.z-vLift>=sectorInfo[own].y-1.0) {
                vec4 entry=sectorInfo[uint(c.bankColor.w)+own];
                float stretches=floor(entry.y/2.0);
                there=vec3(entry.x,entry.y-2.0*stretches,entry.z);
                there=bankFilm(there,cell,sectorInfo[own].y);   // world/fog_march.glsl
                if(sectorInfo[own].w>0.0) there.x+=bankWave(vWorld.xy,sectorOpen(own));   // out under the sky: the wind's swells (fog_bank.glsl)
                // A draft's stream (dry ice) lying across the floor here: each
                // stretch a ribbon, its edge ragged in noise drifting along it a
                // step per tic, raising the bank's top where it is deeper.
                float stream=0.0;
                for(uint i=0u;i<uint(stretches);++i) {
                    vec4 ab=sectorInfo[uint(c.bankColor.w)+uint(entry.w)+2u*i],wd=sectorInfo[uint(c.bankColor.w)+uint(entry.w)+2u*i+1u];
                    vec2 d=ab.zw-ab.xy;float t=clamp(dot(vWorld.xy-ab.xy,d)/max(dot(d,d),1e-4),0.0,1.0);
                    vec2 way=d/max(length(d),1e-3);
                    float ragged=0.7+0.6*wearNoise(vWorld.xy-way*floor(c.fog.w*35.0)*0.4,20.0,0x7f4a7c15u);
                    float off=length(vWorld.xy-ab.xy-d*t)/max(mix(wd.x,wd.y,t)*ragged,1.0);
                    stream=max(stream,mix(wd.z,wd.w,t)*(1.0-smoothstep(0.5,1.0,off)));
                }
                // A stream is thicker than a layer: three times the bank there.
                if(stream>0.0) {there.x=max(there.x,sectorInfo[own].y+stream);there.y=max(there.y,3.0*saturate(stream/3.0));}            }
            vec4 bank=bankMarch(vWorld,there,emission);   // world/fog_march.glsl
            color.rgb=color.rgb*bank.a+bank.rgb;
        }
    }
    // The tone curve over the exposure (worked out above).
    // (In whole-level lighting always: its lamps reach past white whether the eye adapts or not.)
    float day=c.bake.x>1.5?2.0:c.phobos.w;
    if(c.effects.z==0.0) color.rgb=toneCurve(color.rgb*exposure,day,c.shadowSkip.z>0.0,EYE_LONGER);
    // Where the light itself burns out (a lit room seen from a dark one), the paint's dark texels
    // burn with the bright ones: the shoulder alone took the bright paint to white and left the
    // dark between it, and Doom's contrasty art stood rough in the glare. By the light on the
    // texel, not its own value: by that the bright texels went first and the contrast grew.
    // Lost Coast's clip flattened such places to white outright; this only leans that way.
    if(c.effects.z==0.0&&day>1.0) {
        // (From 1.2 to 3.2 and up to the fourth power a well-lit corridor seen from a dark room
        // went white as the sun.)
        // (Under the longer shoulder, as far later as that reaches white: from 4.5 to 9 at its full length.)
        float longer=EYE_LONGER;
        float burn=smoothstep(mix(2.2,4.5,longer),mix(4.5,9.0,longer),dot(curved?realLight:illumination,vec3(0.299,0.587,0.114))*exposure);   // in real light
        if(burn>0.0) {
            vec3 under=min(color.rgb,vec3(1.0));
            color.rgb=1.0-pow(1.0-under,vec3(1.0+burn))+(color.rgb-under);
        }
    }
    if(c.effects.z==32.0) color.rgb=1.0-color.rgb;
    // A distance fog as in Turok (DERPINFO farfog): everything fades to one
    // colour, which is also all there is behind it; past its far end nothing
    // is drawn. After the exposure, so the fully fogged matches the clear.
    if(c.farFog.w>0.0&&(vMode&MODE_SCREEN)==0u)
        color.rgb=mix(color.rgb,c.farFog.rgb,saturate((length(vWorld-c.eye.xyz)-c.farFogRange.x)/max(c.farFogRange.y-c.farFogRange.x,1.0)));
    if((vMode&MODE_FUZZ)!=0u) {color.rgb*=0.3;color.a=0.65;}
#ifndef OPAQUE
    // MODE_SOFT: effect sprites (explosions, puffs, fogs). They dissolve on
    // an ordered dither in Doom pixels toward their sector's floor and
    // ceiling, and their depth is pulled toward the eye by vSun.x so walls
    // they stand against no longer slice the billboard.
    float depth=gl_FragCoord.z;
    if((vMode&MODE_SOFT)!=0u&&!wound) {
        vec4 info=sectorInfo[(vMode>>MODE_SECTOR_SHIFT)-1u];
        float room=min(vWorld.z-info.y,info.w>0.0?1e4:info.z-vWorld.z);
        // (vSun.y at 1: no dissolve. The physical explosion's cards, explosions.cpp: their rays stop at the map themselves.)
        if(vSun.y<0.5&&saturate(room/12.0)<bayer4(ivec2(floor(gl_FragCoord.xy/max(c.fx2.x,1.0))))) discard;
        float n=c.projection.z,f=c.projection.w,z=max(n,vDistance-vSun.x);
        depth=f/(f-n)-n*f/((f-n)*z);
    }
    // OVERLAY draws the weapon in the pass without a depth target, where Metal
    // on Intel GPUs rejects a shader that writes depth.
#if !defined(CUTOUT)&&!defined(COVERAGE)&&!defined(OVERLAY)
    gl_FragDepth=depth;
#endif
#else
    // Mirror pass (water = plane,0,0,1): alpha holds how near the point is
    // to the liquid surface along the mirrored ray, sharp within a step's
    // height, gone a couple of storeys up (clear water, c.eye.w: a whole
    // hall up). Blended geometry keeps it.
    if(c.water.z==0.0&&c.water.w>0.0) {
        float along=max(vWorld.z-c.water.x,0.0)/max(abs(normalize(vWorld-c.eye.xyz).z),0.05);
        color.a=1.0-smoothstep(16.0,mix(256.0,1024.0,c.eye.w),along);
    }
#endif
    // Shore ripples drawn by the liquid itself (F4 "Shore ripples: In the liquid"). On water the
    // flow moves (world/flow.glsl) they follow its current (flowShoreRipple); none on a current the
    // flow doesn't draw (vTint.g -1, geometry.cpp's scroll), which runs past its banks.
    if(HAS_LIQUID&&ripple.x!=0.0&&!sprite&&!iceSheet&&normal.z>0.5&&cycleMean.a>0.0&&c.effects.z==0.0) {
        if(flowingFloor()) color.rgb=flowShoreRipple(color.rgb,vWorld,ripple,rippleShape,cycleMean.rgb,vDistance);
        else if(vTint.g>-0.5) color.rgb=shoreRipple(color.rgb,vWorld,ripple,rippleShape,cycleMean.rgb,vDistance);
    }
    outColor=color;
}
