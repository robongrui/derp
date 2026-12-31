/* The relit weapon: its light probe of the surroundings, draws, and the
   crosshair. */
#include "internal.h"

namespace doom3d {
// Weapon frames to relight (weapon_lighting.h), keyed below the WAD lumps:
// the de-lit artwork with its normals in B/A, two transparent columns, then
// its gloss in R; with a material table (weapon_materials.cpp) also calm in G
// (leather and cloth), the material in B (16 a step) and the glow's spill in A.
static Image relitWeaponArt(int lump,int w,int h,int left,int top,const byte *pixels) {
    int stride=2*w+2;
    const byte *palette=(const byte*)W_CacheLumpName((char*)"PLAYPAL",PU_CACHE);
    const WeaponMaterialFrame *frame=weaponMaterials(lump,w,h,pixels);
    auto maps=doom_weapon_delight(w,h,pixels,palette,true,true,frame?frame->materials.data():nullptr);
    // Its true shape and polish instead of the guess, where the weapon pack has the frame (weapon_pack.cpp).
    if(settings.weaponArt) weaponPackShape(lump,w,h,frame,maps);
    std::vector<byte> packed((size_t)stride*h*4,0);
    for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
        size_t i=(size_t)y*w+x;byte *art=&packed[((size_t)y*stride+x)*4];
        art[0]=maps.pixels[2*i];art[1]=maps.pixels[2*i+1];art[2]=maps.normals[2*i];art[3]=maps.normals[2*i+1];
        byte *spare=&packed[((size_t)y*stride+w+2+x)*4];
        spare[0]=maps.gloss[i];
        if(frame) {
            int material=frame->materials[i];
            spare[1]=material==GAME_WM_LEATHER||material==GAME_WM_CLOTH?255:material==GAME_WM_WOOD||material==GAME_WM_STONE?128:0;
            spare[2]=(byte)(material*16+8);
            spare[3]=frame->spill.empty()?0:frame->spill[i];
        }
    }
    Image image;image.pixels=std::move(maps.pixels);image.opaque=false;
    image.width=w;image.height=h;image.left=left;image.top=top;
    image.texture=gpuCreateTexture(GpuFormat::RGBA8,stride,h,packed.data(),stride*4);
    if(!image.texture) I_Error((char*)"Could not allocate a GPU texture");
    return image;
}
static Image &weaponImage(int lump) {
    // F4 "Weapon materials" or "Weapon art" switched: every relit frame is made again.
    static int madeWith=-1;static std::vector<int> made;
    int with=settings.weaponMaterials+2*settings.weaponArt;
    if(madeWith!=with) {
        for(int key:made)images.erase(key);
        made.clear();madeWith=with;
    }
    int key=INT_MIN/2-lump; auto found=images.find(key); if(found!=images.end()) return found->second;
    made.push_back(key);
    const Image &source=lumpImage(lump,false);
    return images.emplace(key,relitWeaponArt(lump,source.width,source.height,source.left,source.top,source.pixels.data())).first->second;
}
// At level load (sprite_precache.cpp): a weapon frame's relit image made
// ahead, so its first showing in play costs nothing.
void precacheWeaponImage(int lump) {if(settings.weaponLighting)weaponImage(lump);}
// What the relit weapon sees around it, in the view's frame: ahead, behind,
// right, left, up and down (rgb). Five rays a direction walk the
// bake map from the eye; each hit shows its surface's average color under
// its sector and baked light, plus its glow, as world.frag draws it. Eased
// over about a tenth of a second so single rays changing what they hit don't
// flicker. The shader lights the weapon with it as an ambient cube, and its
// glossy and grazing edges mirror it, so a bright wall ahead creeps over the
// weapon's outline even when no light reaches the player.
// The w's, the underglow (weapon_underglow): the same rays, where they land on a
// glowing liquid floor close by (nukage, slime, lava), light the weapon from
// below. The first three w's: its glow colour (brightest channel 1); the fifth:
// which side of the view it lies on (-1 left, 1 right, 0 all round or ahead);
// the sixth: how much of it there is (0-1). No rays of its own.
float weaponProbe[24]={};
static std::array<float,18> weaponProbeTarget={};
static float weaponGlowAmount=0,weaponGlowSide=0;static std::array<float,3> weaponGlowColor={};
static uint64_t weaponProbeTime=0;static unsigned weaponProbeSerial=~0u;
static void updateWeaponProbe(const Uniforms &camera,sector_t *sector) {
    uint64_t now=SDL_GetTicksNS();
    bool fresh=weaponProbeSerial!=r_levelserial;
    weaponProbeSerial=r_levelserial;
    if(bakeMap.sectors.size()!=(size_t)numsectors)return;
    const float *axes[3]={camera.forward,camera.right,camera.up};
    float eye[3]={camera.eye[0],camera.eye[1],camera.eye[2]};
    const BakeSector &own=bakeMap.sectors[sector-sectors];
    eye[2]=std::clamp(eye[2],own.floor+1,std::max(own.floor+1,own.ceiling-1));
    bool glow=settings.emissive;
    auto lit=[&](const std::array<float,3> &albedo,const Image *image,int at,const uint8_t *baked,float out[3]) {
        float level=lighting(&sectors[at]),shown[3]={};
        if(baked) {lightFromBytes(baked,shown);fillHeadroom(shown,level);}
        float cover=glow&&image&&image->emissionWeight>0?image->emissionCoverage:0;
        for(int c=0;c<3;++c)out[c]=albedo[c]*(level+shown[c])*(1-cover)+(cover>0?image->emissionColor[c]*cover*0.9f:0);
    };
    auto radiance=[&](const BakeHit &hit,float out[3]) {
        if(hit.kind==BakeHit::thing) {lit({0.4f,0.4f,0.4f},nullptr,hit.sector,nullptr,out);return;}
        if(hit.kind==BakeHit::wall) {
            const line_t &line=lines[hit.line];
            int side=line.frontsector==&sectors[hit.sector]?0:1;
            if(line.sidenum[side]<0) side^=1;
            const side_t &facing=sides[line.sidenum[side]];
            short texture=hit.part==1?facing.toptexture:hit.part==2?facing.bottomtexture:facing.midtexture;
            Image *image=texture>0?&wallImage(texturetranslation[texture]):nullptr;
            const uint8_t *baked=nullptr;
            const BakeStrip &strip=bakeStrips.size()>(size_t)hit.line*2+side?bakeStrips[(size_t)hit.line*2+side]:BakeStrip{};
            if(!wallBakeCells.empty()&&strip.x>=0) {
                float along=(hit.x-strip.ax)*strip.dx+(hit.y-strip.ay)*strip.dy;
                int column=std::clamp((int)std::floor(along*strip.scale),0,strip.width-1);
                int row=std::clamp((int)std::floor((hit.z-strip.low)*strip.scale),0,strip.height-1);
                baked=&wallBakeCells[4*((size_t)(strip.y+row)*atlasStride+strip.x+column)];
            }
            lit(image?averageColor(*image):std::array<float,3>{0.5f,0.5f,0.5f},image,hit.sector,baked,out);
            return;
        }
        bool ceiling=hit.kind==BakeHit::ceiling;
        int pic=ceiling?sectors[hit.sector].ceilingpic:sectors[hit.sector].floorpic;
        Image &image=lumpImage(firstflat+flattranslation[pic],true);
        const uint8_t *baked=nullptr;
        if(!flatLightCells.empty()) {
            int cx=std::clamp((int)std::floor((hit.x-mapOrigin[0])/mapCell),0,mapWidth-1);
            int cy=std::clamp((int)std::floor((hit.y-mapOrigin[1])/mapCell),0,mapHeight-1);
            baked=flatCell(ceiling?ceilingLight:floorLight,(size_t)cy*mapWidth+cx);
        }
        lit(averageColor(image),&image,hit.sector,baked,out);
    };
    // The underglow: a ray landing on a glowing liquid within a few steps counts whole,
    // however little of the flat's art glows, fading out from 160 to 448 units away.
    bool underglow=glow&&settings.weaponUnderglow;
    float glowSeen=0,glowSide=0;std::array<float,3> glowColor={};
    auto liquidGlow=[&](const BakeHit &hit,const float direction[3]) {
        int pic=sectors[hit.sector].floorpic;
        if(liquidLook(pic)==LIQUID_LOOK_NONE)return;
        const Image &image=lumpImage(firstflat+flattranslation[pic],true);
        if(image.emissionWeight<=0||image.emissionCoverage<=0)return;
        float dx=hit.x-eye[0],dy=hit.y-eye[1],dz=hit.z-eye[2];
        float far=std::clamp((std::sqrt(dx*dx+dy*dy+dz*dz)-160)/288,0.0f,1.0f);
        float weight=1-far*far*(3-2*far);
        if(weight<=0)return;
        glowSeen+=weight;
        glowSide+=weight*(direction[0]*camera.right[0]+direction[1]*camera.right[1]+direction[2]*camera.right[2]);
        for(int c=0;c<3;++c)glowColor[c]+=weight*image.emissionColor[c];
    };
    std::array<float,18> target={};
    for(int axis=0;axis<6;++axis) {
        float sign=axis&1?-1.0f:1.0f;const float *main=axes[axis/2],*a=axes[(axis/2+1)%3],*b=axes[(axis/2+2)%3];
        // The axis and four rays tilted 35 degrees around it.
        static const float tilt[5][2]={{0,0},{0.7f,0},{-0.7f,0},{0,0.7f},{0,-0.7f}};
        for(const auto &t:tilt) {
            float direction[3],length=0,out[3]={};
            for(int c=0;c<3;++c){direction[c]=main[c]*sign+a[c]*t[0]+b[c]*t[1];length+=direction[c]*direction[c];}
            length=std::sqrt(length);for(float &c:direction)c/=length;
            BakeHit hit;
            if(traceRay(bakeMap,(int)(sector-sectors),eye[0],eye[1],eye[2],direction,2048,SkyCeiling::escape,&hit)||hit.kind==BakeHit::none) {
                // Open sky above, or nothing within reach: the sky's light, or the room's.
                float level=lighting(sector);
                for(int c=0;c<3;++c)out[c]=direction[2]>0.3f&&skyLevel>0?skyTint[c]*skyLevel:0.5f*level;
            } else {
                radiance(hit,out);
                if(underglow&&hit.kind==BakeHit::floor)liquidGlow(hit,direction);
            }
            for(int c=0;c<3;++c)target[axis*3+c]+=out[c]/5;
        }
    }
    float seconds=fresh||!weaponProbeTime?1.0f:std::min(0.1f,(now-weaponProbeTime)/1e9f);
    weaponProbeTime=now;float blend=1-std::exp(-seconds/0.1f);
    for(int i=0;i<18;++i) {
        weaponProbeTarget[i]+=(target[i]-weaponProbeTarget[i])*blend;
        weaponProbe[(i/3)*4+i%3]=weaponProbeTarget[i];
    }
    // Standing over the liquid about four of the thirty rays land on it close by: full glow.
    // Its colour comes at once on first sight, so the glow fades in already coloured.
    if(glowSeen>0) {
        float peak=std::max({glowColor[0],glowColor[1],glowColor[2],1e-4f});
        for(int c=0;c<3;++c)weaponGlowColor[c]+=(glowColor[c]/peak-weaponGlowColor[c])*(weaponGlowAmount<0.02f?1.0f:blend);
    }
    weaponGlowAmount+=(std::min(1.0f,glowSeen/4)-weaponGlowAmount)*blend;
    weaponGlowSide+=((glowSeen>0?glowSide/glowSeen:0.0f)-weaponGlowSide)*blend;
    for(int c=0;c<3;++c)weaponProbe[c*4+3]=weaponGlowColor[c];
    weaponProbe[4*4+3]=weaponGlowSide;weaponProbe[5*4+3]=weaponGlowAmount;
}
// The weapon's place on the screen at the last tic (beforeTic), so its bob,
// raise and lower blend between tics like the world. The flash follows the
// weapon, so every layer moves by the weapon's blend.
static fixed_t oldWeaponX,oldWeaponY;
static bool oldWeaponSaved;
void saveWeaponPlace() {
    const pspdef_t &weapon=players[displayplayer].psprites[0];
    oldWeaponX=weapon.sx;oldWeaponY=weapon.sy;oldWeaponSaved=weapon.state!=nullptr;
}
bool muzzleFireHidesFlash(int weapon);   // muzzle_fire.cpp
// The layer the weapon is drawn in (gpu3d/draw.cpp): the 320x200 frame's rows, and across the view
// where the view is wider than the frame. Raven cut their swings at the frame's edges, and the 2025
// re-release WADs draw them on past it (Hexen's fist, axe, hammer, Quietus; Heretic's staff); drawn
// in the frame alone, the GPU dropped all of that. Positions are laid in the frame (x/160-1) and
// then taken across: scale and offset from the frame's -1..1 to the layer's.
static float layerScale=1,layerOffset=0;
void weaponLayerFrame(float uiX,float uiW,float layerX,float layerW) {
    if(layerW<=0) {layerScale=1;layerOffset=0;return;}
    layerScale=uiW/layerW;layerOffset=(2*(uiX-layerX)+uiW)/layerW-1;
}
std::vector<SpriteDraw> weaponDraws(const Uniforms &camera) {
    std::vector<SpriteDraw> draws;
    player_t *player=&players[displayplayer];
    float shiftX=0,shiftY=0;
    if(ticSaved&&oldWeaponSaved&&player->psprites[0].state) {
        float dx=units(oldWeaponX)-units(player->psprites[0].sx),dy=units(oldWeaponY)-units(player->psprites[0].sy);
        // A jump (a new weapon's own place) is taken whole.
        if(std::abs(dx)<64&&std::abs(dy)<64) {shiftX=dx*(1-renderFraction);shiftY=dy*(1-renderFraction);}
    }
    if(settings.weaponLighting&&camera.effects[2]==0&&player->mo)updateWeaponProbe(camera,player->mo->subsector->sector);
    // Authored's kick (p_kick.c): his leg over the gun, which gives it room.
    int kickFrame=0;float kickDip=0;
    bool kicking=Game_Kick(displayplayer,&kickFrame,&kickDip)!=0;
    // Partial invisibility: the hands go to a spectre's fuzz, flickering in
    // its last 128 tics as id's did (R_DrawPSprite), the warning it runs out.
    int invisible=player->powers[pw_invisibility];
    unsigned fuzz=invisible>4*32||(invisible&8)?MODE_FUZZ:0u;
    // One layer: a weapon frame, its flash, or the kicking leg.
    // most: the most of the light round the eye it takes (a gun all of it).
    // glow: a frame's glow colour for its spill (weapon_materials.cpp), or null.
    auto layer=[&](Image &image,float x,float y,bool flipped,bool bright,bool relit,Image *blood,float most,const std::array<float,3> *glow=nullptr) {
        std::vector<Vertex> weapon;
        float u0=flipped?image.width:0,u1=flipped?0:image.width;
        float light=bright?1.0f:sunLightAt(camera.eye[0],camera.eye[1],player->mo->subsector->sector,
                flowLightAt(camera.eye[0],camera.eye[1],player->mo->subsector->sector,
                seamLightAt(camera.eye[0],camera.eye[1],player->mo->subsector->sector,roomPulse(player->mo->subsector->sector,lighting(player->mo->subsector->sector)))));
        screenQuad(weapon,x/160-1,1-y/100,image.width/160.0f,image.height/100.0f,u0,0,u1,image.height,light,
            MODE_SCREEN|MODE_SPRITE|fuzz|(relit?MODE_RELIT|(flipped?MODE_FLIPPED:0u):0u)|(bright?MODE_WEAPON_FLASH:0u));
        // The glow's colour as its share of each channel (sunU red, sunV green; -1: no spill), for the
        // spill in weapon.glsl: the screen weapon has no sun of its own.
        if(glow&&relit&&settings.weaponGlowLight) {
            float sum=(*glow)[0]+(*glow)[1]+(*glow)[2];
            for(auto &vertex:weapon) {vertex.sunU=(*glow)[0]/sum;vertex.sunV=(*glow)[1]/sum;}
        }
        // The weapon takes a restrained, capped share of the light around the
        // eye so nearby lamps tint it without washing out the artwork.
        if(!bright) {
            StaticSample statics;
            auto baked=bakedLightAt(camera.eye[0],camera.eye[1],camera.eye[2],player->mo->subsector->sector,&statics);
            // Whole-level lighting: the light round the eye is all the weapon has (no level lies
            // under it: indoors the room's fill, outside only the sun), so it takes it in full.
            if(settings.lightModel==1&&bakedLightsActive)for(float &c:baked)c=std::min(1.0f,c);
            else for(float &c:baked)c=std::min(0.5f,c*0.4f);
            for(float &c:baked)c=std::min(c,most);
            unsigned tint=packedLampTint(statics,light);
            for(auto &vertex:weapon) {vertex.red=baked[0];vertex.green=baked[1];vertex.blue=baked[2];vertex.lampTint=tint;}
            if(relit) {
                // Lights that reach the weapon, which the shader places about
                // ten units ahead of the eye; the flashlight only tints it.
                // With bake-only lights the static light's direction comes
                // packed as for sprites.
                float low[3],high[3];unsigned mask[2]={},packedStatics=0;
                for(int c=0;c<3;++c) {
                    float at=camera.eye[c]+camera.forward[c]*10-camera.up[c]*5;
                    low[c]=at-12;high[c]=at+12;
                }
                for(unsigned n=0;n<flashes.count;++n) {
                    const auto &light=flashes.lights[n];
                    if((int)n==weaponGlowIndex)continue;   // its own glow: the spill (weapon.glsl)
                    if(!fogOnly[n]&&light.direction[3]<=0&&doom_flash_reaches_bounds(&light,low,high))mask[n/32]|=1u<<(n%32);
                }
                float towards=std::sqrt(statics.towards[0]*statics.towards[0]+statics.towards[1]*statics.towards[1]+statics.towards[2]*statics.towards[2]);
                if(bakeOnlyActive&&statics.amount>0&&towards>1e-6f) {
                    for(int c=0;c<3;++c)packedStatics|=(unsigned)std::lround((statics.towards[c]/towards*0.5f+0.5f)*255)<<(8*c);
                    packedStatics|=(unsigned)std::lround(std::clamp(towards/statics.amount,0.0f,1.0f)*255)<<24;
                }
                for(auto &vertex:weapon) {std::copy(mask,mask+2,vertex.lightMask);vertex.statics=packedStatics;}
            }
        }
        // Gore: the blood on it, over its frame, lit as the frame (gun_blood.cpp).
        std::vector<Vertex> coat;
        if(blood) {coat=weapon;for(Vertex &vertex:coat)vertex.mode&=~(MODE_RELIT|MODE_FLIPPED);}
        draws.push_back({&image,std::move(weapon)});
        if(blood)draws.push_back({blood,std::move(coat)});
    };
    // Lower beside a narrow status bar, to reach the screen's bottom (status_bar.cpp).
    const float base=viewwindowy+viewheight/2.0f-100+weaponDrop();
    for(int i=0;i<NUMPSPRITES;++i) {
        auto psp=player->psprites[i];if(!psp.state)continue;
        // A bullet gun's flash frame gives way to the fire drawn at its barrel (muzzle_fire.cpp).
        if(i==ps_flash&&muzzleFireHidesFlash(player->readyweapon))continue;
        auto sf=sprites[psp.state->sprite].spriteframes[psp.state->frame&FF_FRAMEMASK];
        bool bright=psp.state->frame&FF_FULLBRIGHT;
        int lump=firstspritelump+sf.lump[0];
        // A frame with materials (weapon_materials.cpp) is relit though the game draws it
        // fullbright: only what is painted as glowing glows (weapon.glsl), not the hand
        // holding it (Hexen's Quietus is fullbright in every frame).
        const WeaponMaterialFrame *materials=nullptr;
        if(settings.weaponLighting) {
            const Image &art=lumpImage(lump,false);
            materials=weaponMaterials(lump,art.width,art.height,art.pixels.data());
            if(materials)bright=false;
        }
        // MODE_RELIT on the screen: the weapon relit per pixel from its own
        // normals, its painted light taken out.
        bool relit=settings.weaponLighting&&!bright;
        Image &image=relit?weaponImage(lump):lumpImage(lump,false);
        layer(image,units(psp.sx)+shiftX-image.left-kickDip*12,base+units(psp.sy)+shiftY-image.top+kickDip*36,
              sf.flip[0],bright,relit,i==0?gunBloodImage(lump):nullptr,1,materials&&materials->glowing?&materials->glowColor:nullptr);
    }
    if(kicking) {
        // Placed as a weapon frame at rest is: sx 1, sy 32.
        // Relit with the guns, its paint kept (kick_view.cpp); as painted, its paint carries its own
        // light, so under a bright lamp it stops short of white.
        bool relit=settings.weaponLighting;
        Image &image=kickImage(kickFrame,relit);
        layer(image,1.0f-image.left,base+32-image.top,false,false,relit,nullptr,relit?1.0f:0.75f);
    }
    for(SpriteDraw &draw:draws)for(Vertex &vertex:draw.vertices)vertex.x=vertex.x*layerScale+layerOffset;
    return draws;
}
std::vector<Vertex> crosshairVertices(float worldW,float worldH) {
    std::vector<Vertex> cross;
    if(!worldPending||!settings.crosshair||menuactive)return cross;
    float px=2/worldW,py=2/worldH;
    screenQuad(cross,-7*px,py,5*px,2*py,0,0,1,1);screenQuad(cross,2*px,py,5*px,2*py,0,0,1,1);
    screenQuad(cross,-px,7*py,2*px,5*py,0,0,1,1);screenQuad(cross,-px,-2*py,2*px,5*py,0,0,1,1);
    return cross;
}
} // namespace doom3d
