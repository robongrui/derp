// Caustics: rippling light from liquids on walls, ceilings and sprites.
// Part of world.frag, which declares the resources these read.
// The ripples' pattern (one rule with the light under the sea, world/sea_caustics.glsl): bright
// lines where two slowly drifting fields meet, in whole 2-unit texels and four steps, a tic at a
// time. at: where on the surface, in map units, already carried along by the water's current.
// stir (0-1): how stirred the water is (caustics.cpp's causticFlow): still water drifts slowly in
// broad lines; under a fall it boils, fast and sharp. sharp (0-1): how near the waterline, where
// the light gathers into thin lines.
float seaNoiseW(vec2 p);   // world/sea_caustics.glsl, later in world.frag
float causticFlow(vec2 at,float stir,float sharp,float tic) {
    vec2 p=(floor(at/2.0)+0.5)*2.0;
    float t=tic*mix(0.006,0.035,stir);
    float a=seaNoiseW(p/23.0+t*vec2(0.9,0.4)),b=seaNoiseW(p/17.0+vec2(17.3,-4.1)+t*vec2(-0.6,0.8));
    float l=saturate(1.0-abs(a-b)*mix(3.0,6.5,max(sharp,stir*0.6)));
    return round(l*l*4.0)/4.0;
}
// Whole-level lighting: the light that falls on the water at this cell, as the bake left it
// (lamps and bounce, the sky's light within it) and, under the sky, the sun as lightRule puts
// it on the ground. The ripples are that light thrown back, so they follow it: a dark pool
// throws nothing, a sunlit one throws daylight.
vec3 causticWaterLight(ivec2 pick,vec4 water) {
    ivec2 lightSize=textureSize(flatLight,0),layer=max(lightSize/ivec2(1,4),ivec2(1)),at=clamp(pick,ivec2(0),layer-1);
    vec3 light=storedLight(texelFetch(flatLight,at,0).rgb)+storedLight(texelFetch(flatLight,at+ivec2(0,2*layer.y),0).rgb);
    if(water.w!=0.0&&c.sun.w>0.0&&c.fx2.y>0.0&&c.bake.y>0.0) {
        float visible=texelFetch(contact,clamp(pick,ivec2(0),textureSize(contact,0)-1),0).b;
        light+=c.sun.rgb*water.x*(c.outdoor.x+c.outdoor.y)*visible*max(c.phobos.w,1.0);
    }
    return light;
}
// Walls: liquids sit in pits, so the light the water reflects plays on their
// sides, those that face water they can see (caustics.cpp: no light round a
// pillar). The pattern drifts (causticFlow), carried by the water's current and
// faster and sharper where it is stirred, most where a fall lands. Walls sample
// one cell toward their visible side and fade with height above their floor.
// (The flat's own frames, and the computed layers from them, no longer shape it:
// they pulsed on the spot.) Ceilings (FEATURE_CEILING_CAUSTICS) take the pattern in map space,
// so they mirror the floor below, and fade as their sector gets taller.
// The ripples follow the light on the water, not on the wall: with whole-level
// lighting the bake's light at the water's cell (causticWaterLight), in that
// light's colour with a hint of the liquid's; otherwise the liquid's sector light,
// nothing below mid levels, full in bright rooms. Nukage, slime and lava glow
// by themselves and keep a weak ripple in their own colour. world.frag lights
// the texel with them (its albedo times them), as sprites already were. Dynamic lights reaching this point
// (the flashlight; with FEATURE_CAUSTICS_SHOTS also muzzle flashes and shots; static
// lights only for the share the bake lacks) add their own: a flat surface mirrors the point below the
// water, and where the ray toward that mirror image meets the water over a
// liquid cell, the reflection lands here. It fades over its whole path, down
// to the water and back up, faster than the direct light since the waves
// spread it (the flashlight's long cone; short lights fade over their radius
// anyway). FEATURE_CAUSTICS_ANGLE: water reflects more the flatter the light strikes
// (Schlick's Fresnel), so aiming across a pool lights the walls and aiming
// down barely does. The layer follows each light's distance from the water,
// weighted by brightness. Light that passes through the liquid takes its
// tint; what the surface reflects keeps the light's own color, so the
// brightest lines also catch a little of it.
// Sprites take the same light on their billboard (they face the eye), fading
// with height above the water rather than above a sector floor.
#include "pool_ice.glsl"
float waterIce(vec2 t);   // world/water_ice.glsl, later in world.frag
vec3 caustics(vec3 world,vec3 normal,uint sector,bool sprite) {
    uint flags=uint(c.flashlightTint.w);
    bool ceiling=normal.z<-0.5;
    vec2 at=ceiling?world.xy:world.xy+normal.xy/c.map.z;
    // Two layers, the second below the first (caustics.cpp): the top one read linearly, kept off
    // the last half row so the second layer doesn't bleed into it.
    ivec2 mapSize=textureSize(causticMap,0)/ivec2(1,2);
    vec2 g=(at-c.map.xy)*c.map.z;
    float proximity=textureLod(causticMap,vec2(g.x,min(g.y,float(mapSize.y)-0.5))/vec2(mapSize.x,2*mapSize.y),0.0).a;
    if(proximity<0.004) return vec3(0);
    ivec2 pick=clamp(ivec2(floor(g)),ivec2(0),mapSize-1);
    // A ceiling reads only cells of its own sector: a cell straddling the
    // edge of a raised lift in a pool, or a void cell behind it (filled in
    // for walls), would put the pool's ripples on the lift's ceiling.
    if(ceiling&&!sprite&&uint(round(texelFetch(seams,pick,0).x*65535.0))!=sector) {
        ivec2 q=ivec2(floor(g-0.5));bool found=false;
        for(int n=0;n<4&&!found;++n) {
            ivec2 o=clamp(q+ivec2(n&1,n>>1),ivec2(0),mapSize-1);
            if(uint(round(texelFetch(seams,o,0).x*65535.0))==sector) {pick=o;found=true;}
        }
        if(!found) return vec3(0);
    }
    uvec4 cell=uvec4(round(texelFetch(causticMap,pick,0)*255.0));
    if(cell.a==0u) return vec3(0);
    vec4 water=sectorInfo[cell.r|((cell.g&127u)<<8)];
    vec3 tint=vec3(float(cell.b>>5)/7.0,float((cell.b>>2)&7u)/7.0,float(cell.b&3u)/3.0);
    bool glows=(cell.g&128u)!=0u,whole=c.bake.x>1.5;
    float drive=max(smoothstep(0.5,0.9,water.x),glows?0.3:0.0);
    // The second layer: which way the water lies, its current, how stirred it is.
    uvec4 moving=uvec4(round(texelFetch(causticMap,pick+ivec2(0,mapSize.y),0)*255.0));
    // Light off the water reaches only what faces it (walls; ceilings face it anyway, sprites face
    // the eye). 255: the cell is the water itself, as under a wall that rises out of it.
    float facing=1.0;
    if(!ceiling&&!sprite&&moving.r<255u) {
        float a=float(moving.r)/255.0*6.2831853;
        facing=saturate(dot(normal.xy,vec2(cos(a),sin(a)))*1.5);
        if(facing<=0.0) return vec3(0);
    }
    // Whole-level lighting (c.bake.x 2): a liquid that glows (nukage, slime, lava) is murk, no
    // mirror: it keeps its weak ripple under the open sky too. At a bright yard's full drive its
    // ripples lay over every wall and ceiling near it, on surfaces the solve now leaves dark.
    if(c.bake.x>1.5&&(cell.g&128u)!=0u) drive=min(drive,0.3);
    // The height fade first: where it is nothing, so is all the rest (it multiplies the result),
    // and the lights, the pattern and the ice need not be read.
    vec4 info=sectorInfo[sector];
    // On walls and sprites brightest at the waterline and falling off faster above it (squared).
    float above=world.z-(sprite?water.y:info.y);
    float fade=ceiling?1.0-smoothstep(32.0,224.0,info.z-info.y):1.0-smoothstep(0.0,96.0,above);
    if(!ceiling) fade*=fade;
    if(fade<=0.0) return vec3(0);
    float sharp=ceiling?0.0:1.0-saturate(above/48.0);
    vec3 flash=vec3(0);
    uvec2 mask=world.z>water.y?vLightMask:uvec2(0);
    vec3 mirrored=vec3(world.xy,2.0*water.y-world.z);
    while(any(notEqual(mask,uvec2(0)))) {
        uint word=mask.x!=0u?0u:1u;
        uint i=word*32u+uint(findLSB(mask[word]));
        mask[word]&=mask[word]-1u;
        vec3 from=lights[i].position.xyz;
        if(from.z<=water.y||lights[i].baked>=1.0||(lights[i].direction.w<=0.0&&(flags&FEATURE_CAUSTICS_SHOTS)==0u)) continue;
        vec3 surface=mix(from,mirrored,(from.z-water.y)/(from.z-mirrored.z));
        ivec2 below=clamp(ivec2(floor((surface.xy-c.map.xy)*c.map.z)),ivec2(0),mapSize-1);
        if(texelFetch(causticMap,below,0).a<=0.95||dot(normal,surface-world)<=0.0) continue;
        // The flashlight's long cone fades faster than its direct light; short
        // point lights (flashes, shots) already die off over their radius
        // and only last a moment, so they reflect strongly.
        float spread=lights[i].direction.w>0.0?pow(max(0.0,1.0-length(mirrored-from)/lights[i].position.w),2.0)*1.5:2.5;
        float amount=flashAtOpen(mirrored,i)*spread*(1.0-lights[i].baked);
        if(amount<=0.0||flashAt(surface,i)<=0.0) continue;
        if((flags&FEATURE_CAUSTICS_ANGLE)!=0u) {
            float cosine=(from.z-water.y)/max(length(surface-from),0.001);
            amount*=min((0.02+0.98*pow(1.0-cosine,5.0))/0.14,2.5);
        }
        flash+=lights[i].color.rgb*amount;
    }
    bool flashing=max(flash.r,max(flash.g,flash.b))>=0.004;
    // What the ripples carry. Whole-level lighting: water that doesn't glow throws back the light
    // on it (causticWaterLight), in that light's colour with a hint (15%) of its own: a
    // reflection keeps the colour of what it reflects; the flat's colour is the artist's word for
    // water. Glowing liquids are their own light, in their own colour. (Otherwise as it was:
    // the liquid's colour, by its sector's light.)
    vec3 hue=whole&&!glows?mix(vec3(1),tint,0.15):tint;
    vec3 shine=whole&&!glows?min(causticWaterLight(pick,water),vec3(3.0)):vec3(min(drive,3.0));
    bool shining=max(shine.r,max(shine.g,shine.b))>=0.004;
    if(!shining&&!flashing) return vec3(0);
    // The pattern rides the water's current (moving.gb, map units a tic): on a ceiling as the water
    // below moves, on a wall along it. Walls: light thrown up off the waves meets the wall at a
    // low angle and lands spread sideways, so the pattern runs in streaks 2.5 times as wide as
    // tall (still whole texels).
    float tic=floor(c.fog.w*35.0),stir=float(moving.a)/255.0;
    vec2 carried=world.xy-(vec2(moving.gb)-128.0)/32.0*tic;
    vec2 coord=ceiling?carried:vec2(dot(carried,vec2(-normal.y,normal.x))/2.5,water.y-world.z);
    float l=causticFlow(coord,stir,sharp,tic);
    // Caustics move light about, they don't make it: the lines brighten, the gaps between them
    // darken a little. Still water throws a faint shimmer, stirred water the full dance.
    float room=shining?(1.1*l-0.12)*mix(0.35,1.0,stir):0.0;
    float lit=flashing?l:0.0;
    vec3 glint=lit>=1.0?min(flash,vec3(3.0))*0.35:vec3(0);
    // A pool icing over (Phobos) stills its light as the sheet closes, and so does water
    // frozen in the cold (scene3d/water_ice.cpp) under it: the floes dim it, the sheet ends it.
    float iced=max(poolIce(cell.r|((cell.g&127u)<<8)).x,smoothstep(0.35,0.75,waterIce(ceiling||sprite?world.xy:world.xy+normal.xy*12.0)));
    return (hue*(room*shine+lit*min(flash,vec3(3.0)))+glint)*proximity*fade*facing*0.45*(1.0-iced);
}
