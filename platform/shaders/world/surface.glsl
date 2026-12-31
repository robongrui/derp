// Wall and flat texels: filtered reads with palette mips, relief normals for
// surface detail, and crude materials from the palette ramps.
// Part of world.frag, which declares the resources these read.
// Wall and flat texture reads (c.effects.x: 0 crisp, 1 bilinear, 2 sharp
// bilinear). pixel: texels per screen pixel along u and v. Sharp blends each
// texel edge over one screen pixel plus c.texFilter.x texels, so near views
// keep flat texels with clean edges. Once texels shrink below a pixel,
// palette mip levels (c.texFilter.y) take over; between levels only the
// middle half of each step blends, so the nearer level stays crisp longer.
vec4 surfaceLevel(sampler2D source,vec2 uv,vec2 pixel,int level) {
    vec2 scale=vec2(textureSize(source,level))/vec2(textureSize(source,0));
    uv*=scale;
    if(c.effects.x==2.0) uv=sharpen(uv,pixel*scale+c.texFilter.x);
    return indexedAt(source,palette,uv,c.effects.x>0.0,true,level);
}
vec4 surfaceTexture(sampler2D source,vec2 uv,vec2 pixel,float lod) {
    int top=textureQueryLevels(source)-1;
    if(c.texFilter.y==0.0||lod<=0.25||top==0) return surfaceLevel(source,uv,pixel,0);
    lod=min(lod,float(top));
    int level=int(floor(lod));float t=smoothstep(0.25,0.75,lod-float(level));
    vec4 near=surfaceLevel(source,uv,pixel,level);
    if(t<=0.0||level>=top) return near;
    vec4 far=surfaceLevel(source,uv,pixel,level+1);
    near.rgb*=near.a;far.rgb*=far.a;
    vec4 result=mix(near,far,t);
    if(result.a>0.0) result.rgb/=result.a;
    return result;
}
// Cotangent frame from screen derivatives: directions of increasing u and
// v, scaled together so the longer is unit length (one texel per map unit).
// Derivatives are taken once in uniform control flow and passed in.
void textureFrame(vec3 normal,vec3 dp1,vec3 dp2,vec2 duv1,vec2 duv2,out vec3 tangent,out vec3 bitangent) {
    vec3 dp2perp=cross(dp2,normal),dp1perp=cross(normal,dp1);
    tangent=dp2perp*duv1.x+dp1perp*duv2.x;bitangent=dp2perp*duv1.y+dp1perp*duv2.y;
    float scale=inversesqrt(max(1e-12,max(dot(tangent,tangent),dot(bitangent,bitangent))));
    tangent*=scale;bitangent*=scale;
}
// Tilts the face normal against a height slope per texel along u and v.
vec3 tiltNormal(vec3 normal,vec2 slope,vec3 dp1,vec3 dp2,vec2 duv1,vec2 duv2) {
    vec3 tangent,bitangent;textureFrame(normal,dp1,dp2,duv1,duv2,tangent,bitangent);
    return normalize(normal-(slope.x*tangent+slope.y*bitangent));
}
// Surface detail: the texel's relief slope tilts the face normal, so lights
// rake across mortar and panel seams. busy: how grainy the artwork is around
// the texel (0 smooth, 1 coarse). tiles: lay the surface's painted tiles
// unevenly (tiles.glsl).
vec3 detailNormal(vec2 uv,vec3 normal,vec3 dp1,vec3 dp2,vec2 duv1,vec2 duv2,bool tiles,out float busy) {
    ivec2 p=ivec2(floor(uv)),size=textureSize(relief,0);
    vec4 cell=texelFetch(relief,wrapTexel(p,size),0);
    busy=smoothstep(0.06,0.36,cell.b);
    vec2 slope=(cell.rg*255.0-128.0)/127.0;
    if(tiles) slope+=tileSlope(p,size,(vMode&MODE_SPRITE)==0u?vStatic:0u);
    return tiltNormal(normal,slope,dp1,dp2,duv1,duv2);
}
// Crude materials from the palette's ramps: greys and blues read as metal,
// greens as wet slime or panels; browns, tans and flesh stay matte.
float paletteGloss(uint index) {
    if(index>=80u&&index<112u) return 0.35;   // Greys.
    if(index>=192u&&index<208u) return 0.30;  // Blues.
    if(index>=240u&&index<248u) return 0.20;  // Dark blues.
    if(index>=112u&&index<128u) return 0.18;  // Greens.
    if(index>=160u&&index<168u) return 0.12;  // Pale yellows.
    return 0.03;
}
// Highlight sharpness per ramp, for varied highlights: slime and blue panels
// polished, grey metal a little worn, everything else broad.
float paletteShininess(uint index) {
    if(index>=112u&&index<128u) return 40.0;  // Greens.
    if(index>=192u&&index<208u) return 36.0;  // Blues.
    if(index>=240u&&index<248u) return 36.0;  // Dark blues.
    if(index>=80u&&index<112u) return 28.0;   // Greys.
    if(index>=160u&&index<168u) return 16.0;  // Pale yellows.
    return 12.0;
}
// A metal texture (frameMean.a +32) where gloss comes from the ramps: one
// plate with paint and rust on it, so its texels keep close in shine, as
// materialGloss's metal: bare greys a little above the browns and tans of the
// paint, not ten times them. With bounce from the textures' real reflectance
// the paint lost its lift while the bare steel kept its lamp highlights, and
// the paint read as dark holes in the plate.
void paletteMetalGloss(uint index,out float gloss,out float shininess) {
    gloss=paletteGloss(index);shininess=paletteShininess(index);
    if(index>=80u&&index<112u) gloss=0.25;            // Greys: bare steel.
    else if(index>=192u&&index<208u) gloss=0.22;      // Blues.
    else if(gloss<0.15) {gloss=0.15;shininess=14.0;}  // Paint and rust.
}
// How bare a texel of a metal texture (frameMean.a +32, metalSurface in
// scene3d/scene.cpp) is, for highlights in the metal's own colour: steel
// greys and bright brass fully, paint, rust and coloured parts not at all.
float metalness(uint index) {
    vec3 rgb=texelFetch(palette,ivec2(int(index),0),0).rgb;
    float top=max(rgb.r,max(rgb.g,rgb.b)),saturation=(top-min(rgb.r,min(rgb.g,rgb.b)))/max(top,1e-3);
    float luma=dot(rgb,vec3(0.299,0.587,0.114));
    // Brass: a saturated yellow-orange, bright; dull tans are paint, dark
    // oranges rust.
    bool brass=saturation>0.4&&luma>0.35&&rgb.r>=rgb.g&&rgb.g>=rgb.b&&rgb.g>=rgb.r*0.55;
    return brass?1.0:1.0-smoothstep(0.1,0.25,saturation);
}
// A highlight's strength at half vector h. Brushed metal (brushed: how
// much) is brushed along brush, a unit vector in the surface: smooth along
// it, rough across it, so the highlight stretches into a streak across the
// brush lines rather than a round spot that reads as plastic. Anisotropic Blinn-Phong, each
// direction's exponent scaled so the streak keeps the spot's energy.
float highlightAt(vec3 bumped,vec3 h,float shininess,vec3 brush,float brushed) {
    float nh=saturate(dot(bumped,h)),spot=pow(nh,shininess);
    if(brushed<=0.0) return spot;
    float along=dot(h,brush),across=dot(h,cross(bumped,brush));
    float sharp=shininess*4.0,broad=max(shininess/8.0,2.0);
    float exponent=(sharp*along*along+broad*across*across)/max(along*along+across*across,1e-6);
    float streak=pow(nh,exponent)*sqrt((sharp+2.0)*(broad+2.0))/(shininess+2.0);
    return mix(spot,streak,brushed);
}
// The light a highlight is driven by: its brightest channel eased from 1.5
// toward 2, the most the light maps held before they kept light up to 32
// (light_bytes.glsl). A lamp beside a wall may light it past 2, most of all
// in a coloured lamp's own channel, but a highlight that bright burnt out on
// every glossy texel; the diffuse light keeps the headroom.
vec3 highlightLight(vec3 light) {
    float top=max(light.r,max(light.g,light.b));
    if(top<=1.5) return light;
    return light*(1.5+0.5*(1.0-exp(-(top-1.5)/0.5)))/top;
}
// Gloss and highlight sharpness from a texture's material (frameMean.a,
// surfaceMaterial in scene3d/scene.cpp) and the texel's own colour, for
// games whose palettes don't follow DOOM's ramps. Metal shines where it is
// bare (grey) or brass (warm and bright), not where painted or rusted;
// stone and wood stay nearly matte; sprites (2) are judged by colour
// alone, much as DOOM's ramps judge them. 3 + game_surface: 3 stone,
// 4 metal, 5 wood, 6 flesh, 7 soil, 8 liquid; 10 glazed tile: the glaze
// shines evenly over every colour, tight as polished ceramic.
void materialGloss(uint material,uint index,out float gloss,out float shininess) {
    vec3 rgb=texelFetch(palette,ivec2(int(index),0),0).rgb;
    float top=max(rgb.r,max(rgb.g,rgb.b)),saturation=(top-min(rgb.r,min(rgb.g,rgb.b)))/max(top,1e-3);
    float luma=dot(rgb,vec3(0.299,0.587,0.114));
    bool grey=saturation<0.3,brass=rgb.r>=rgb.b*1.4&&rgb.g>=rgb.b&&luma>0.35;
    bool cool=rgb.b>=rgb.r&&saturation<0.6,green=rgb.g>rgb.r*1.2&&rgb.g>rgb.b*1.2;
    gloss=0.03;shininess=12.0;
    if(material==2u) {
        if(grey||cool) {gloss=0.25;shininess=28.0;}
        else if(green) {gloss=0.18;shininess=40.0;}
    } else if(material==4u) {
        // A metal texture is one plate with paint and rust on it, so its
        // texels keep close in shine: bare steel and brass a little above the
        // paint, not three times it. With bounce from the textures' real
        // reflectance the matte texels lost their lift while bare ones kept
        // their lamp highlights, and the paint read as dark holes in the plate.
        if(grey) {gloss=0.25;shininess=28.0;}
        else if(brass) {gloss=0.22;shininess=32.0;}
        else {gloss=0.15;shininess=14.0;}
    } else if(material==3u) {gloss=0.06;shininess=14.0;}
    else if(material==5u) {gloss=0.04;shininess=10.0;}
    else if(material==6u) {gloss=0.12;shininess=20.0;}
    else if(material==8u) {gloss=0.20;shininess=40.0;}
    else if(material==10u) {gloss=0.35;shininess=56.0;}
}
