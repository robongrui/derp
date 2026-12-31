// Back to Saturn X episode 2: a black rock ridge against recreated space (Sky depth;
// scene3d/sky_space.cpp's texture, scene3d/sky_planet.cpp's c.skyRidge). Over the space and its
// planet, nearest last: the glow behind the ridge, hugging its crest and breathing slowly (its
// colour and strength this map: c.skyRidge[0]; how bright the painting has it per column: the
// texture's row 1); a slow band of smoke over the horizon, lit from below by it; red curtains
// falling under the red sky; three flare crosses, soft, warm white, twinkling; then the painted
// rock itself, as the mapper drew it, with a warm rim where the glow catches its crest.
// The texture: row 0 space's colours (sky/space.glsl), row 1 the crest row (R, 0-255) and the
// painted glow (G) per column, then the painting's rows, alpha on the rock.
bool ridgeOn() {return c.skySpace.x>1.5&&c.skySpace.x<2.5&&c.skyRidge[0].w>0.0;}
int ridgeRows() {return textureSize(layers,0).y-2;}
vec4 ridgeTexel(int x,int y) {
    ivec2 s=textureSize(layers,0);
    return texelFetch(layers,ivec2(int(mod(float(x),float(s.x))),clamp(y,0,s.y-1)),0);
}
vec3 ridgeColumn(float col) {   // crest row, painted glow, crest smoothed along the ridge; between columns
    float q=col-0.5;int i=int(floor(q));float f=q-float(i);
    vec4 a=ridgeTexel(i,1),b=ridgeTexel(i+1,1);
    return vec3(mix(a.r,b.r,f)*255.0,mix(a.g,b.g,f),mix(a.b,b.b,f)*255.0);
}
// The painted rock at a column and row, its sky texels left out of the blend.
vec3 ridgeRock(float col,float row) {
    vec2 q=vec2(col,clamp(row,0.5,float(ridgeRows())-0.5))-0.5;
    ivec2 i=ivec2(floor(q));vec2 f=q-vec2(i);
    vec4 t00=ridgeTexel(i.x,i.y+2),t10=ridgeTexel(i.x+1,i.y+2),t01=ridgeTexel(i.x,i.y+3),t11=ridgeTexel(i.x+1,i.y+3);
    float w00=(1.0-f.x)*(1.0-f.y)*t00.a,w10=f.x*(1.0-f.y)*t10.a,w01=(1.0-f.x)*f.y*t01.a,w11=f.x*f.y*t11.a;
    float total=w00+w10+w01+w11;
    if(total<1e-4)return t11.rgb*0.5;
    return (t00.rgb*w00+t10.rgb*w10+t01.rgb*w01+t11.rgb*w11)/total;
}
// A cross as the painting has them: oppressive, not a star, and the level's sun (sky_planet.cpp). A
// thick burning upright beam reaching far up the sky (much less below its crossing), long arms, a
// white-hot core a few pixels wide in a broad pink glow; size scales it. They flicker a little in tic steps.
vec3 ridgeFlare(vec2 at,vec2 centre,vec2 perPixel,float size,float tic) {
    vec2 dq=vec2(at.x-centre.x-1024.0*floor((at.x-centre.x+512.0)/1024.0),at.y-centre.y);   // texels, round the turn
    vec2 q=dq/max(perPixel,vec2(1e-4));             // pixels
    float reach=(dq.y<0.0?110.0:30.0)*size;          // rows up (the row falls going up) and down
    float along=exp(-abs(dq.y)/reach)*(1.0-smoothstep(2.2*reach,3.0*reach,abs(dq.y)));
    float upright=(exp(-abs(q.x)/2.8)+0.45*exp(-abs(q.x)/13.0))*along;
    float arms=exp(-abs(dq.x)/(14.0*size))*(1.0-smoothstep(28.0*size,42.0*size,abs(dq.x)));   // short: long ones met in one line
    float across=(exp(-abs(q.y)/2.5)+0.4*exp(-abs(q.y)/11.0))*arms;
    float core=exp(-dot(q,q)/(70.0*size));
    float flicker=0.9+0.1*spaceHash(vec3(centre,tic));
    return vec3(1.0,0.82,0.82)*(core*2.0+(upright+across)*1.25)*flicker;
}
// The swirl the first two skies are painted with: long arcs of their band colour circling the
// zenith, as if the sky were turning (and it turns, slowly), from the horizon up to about 55
// degrees, the stars above and through it.
vec3 ridgeSwirl(vec3 color,vec3 ray,vec3 band) {
    float elev=asin(clamp(ray.z,-1.0,1.0));
    if(elev<-0.02||elev>1.2)return color;
    float az=atan(ray.y,ray.x)+cloudSeconds()*0.012;
    float fromTop=1.5708-elev;
    float n=spaceFbm(vec3(cos(az)*2.2,sin(az)*2.2,fromTop*38.0),5);
    float streak=pow(saturate(0.5+n*1.7),2.2);
    float cover=smoothstep(-0.02,0.12,elev)*(1.0-smoothstep(0.75,1.15,elev));
    return mix(color,band*(0.35+1.4*streak),cover*(0.25+0.6*streak));
}
// What hangs in the air over the ridge, behind its rock: the glow, the haze, the curtains, the
// flares. above: rows above the (smoothed) crest; profile: how bright the glow is painted there.
vec3 ridgeAir(vec3 color,vec2 at,vec2 perPixel,float above,float profile) {
    // Where the sky's columns wrap round (facing west) the derivative jumps by a whole turn: the
    // flares' cores lit every pixel down that seam in a dashed line.
    bool seam=perPixel.x>16.0;
    float col=at.x,row=at.y;
    float tic=floor(cloudSeconds()*35.0*0.5);        // every other tic
    vec3 glow=c.skyRidge[0].rgb;
    float breathe=0.9+0.07*sin(tic*0.035+col*0.013)+0.06*spaceFbm(vec3(col*0.04,tic*0.004,3.0),2);
    // The glow behind the ridge. Under the painted crest it burns on at full: sky depth's towers stand a
    // little lower than painted, and where it stopped at the crest black space showed in a fat line.
    float lift=max(above,0.0);
    color+=glow*profile*breathe*(exp(-lift/9.0)*0.45+exp(-lift/40.0)*0.1);   // not much: the ridge needs little glow
    // Red curtains falling slowly under the red sky.
    if(c.skyRidge[1].y>0.0&&above>0.0) {
        float n=spaceFbm(vec3(col*0.085,(row-tic*0.25)*0.011,11.0),3);
        float streak=pow(saturate(0.5+n*1.4),3.0)*smoothstep(0.0,30.0,above)*(1.0-smoothstep(140.0,230.0,above));
        color+=vec3(0.55,0.05,0.03)*streak*0.3;
    }
    // The flares, standing up over the rock.
    if(c.skyRidge[1].x>0.0&&!seam)
        color+=ridgeFlare(at,c.skyRidge[2].xy,perPixel,1.0,tic)+ridgeFlare(at,c.skyRidge[2].zw,perPixel,1.4,tic)
              +ridgeFlare(at,c.skyRidge[3].xy,perPixel,0.8,tic);
    return color;
}
// Space painted flat over the ridge (no sky depth's towers): the air, then the rock as painted.
vec3 ridgeOver(vec3 color,float col,float rise) {
    int h=ridgeRows();
    float row=(c.skyRows.x-rise*c.skyRows.y)*float(h);
    vec2 at=vec2(col,row),perPixel=vec2(fwidth(col),fwidth(row));
    vec3 column=ridgeColumn(col);
    float crest=column.x;
    float profile=mix(0.3,1.0,column.y);
    color=ridgeAir(color,at,perPixel,column.z-row,profile);
    // The rock, its crest softened over a pixel or so, warm where the glow catches it.
    float edge=max(perPixel.y,0.35);
    float rock=smoothstep(crest-edge,crest+edge,row);   // the rock's own edge, unsmoothed
    if(rock>0.0) {
        float into=max(row-crest,0.0);
        vec3 r=ridgeRock(col,max(row,crest+0.5))*0.5;   // a dark silhouette: painted grey read as near rock in the air
        r+=c.skyRidge[0].rgb*profile*exp(-into/2.5)*0.35;
        color=mix(color,r,rock);
    }
    return color;
}
// Behind sky depth's towers (spaceBehind), what lies beyond the ridge: space, the planet, the air
// over the ridge. uv: the painting's column and row. The crest is the towers' painted outline (the
// layers texture's row h: R, and B smoothed); the glow's painted brightness the filled sky's just above it.
vec3 spaceBackdrop(vec3 ray,vec2 uv) {
    vec3 color=spaceSky(ray);
    if(planetOn())color=skyPlanetOver(uv,ray,color);
    if(c.skyRidge[0].w<=0.0)return color;
    ivec2 size=depthSize();
    // The crest and the glow's painted brightness averaged along the ridge, a column's own jumped from
    // one to the next and stood up the sky in vertical streaks.
    float soft=0.0,bright=0.0;
    for(int k=-6;k<=6;++k) {
        int x=int(mod(floor(uv.x)+float(k*3),float(size.x)));
        vec4 top=texelFetch(layers,ivec2(x,size.y),0);
        soft+=top.b*255.0;
        vec3 painted=layerColor(texelFetch(layers,ivec2(x,clamp(int(top.r*255.0)-3,0,size.y-1)),0).r);
        bright+=dot(painted,vec3(0.3,0.59,0.11));
    }
    soft/=13.0;bright/=13.0;
    float profile=mix(0.3,1.0,saturate(bright*2.5));
    // The swirl in the painting's band colour (its filled sky between the stars and the glow).
    if(c.skyRidge[1].z>0.0) {
        vec3 band=vec3(0);
        for(int k=0;k<8;++k)for(int y=0;y<3;++y)band+=layerColor(texelFetch(layers,ivec2(k*size.x/8+17,clamp(size.y/2+y*20,0,size.y-1)),0).r);
        color=ridgeSwirl(color,ray,band/24.0);
    }
    return ridgeAir(color,uv,vec2(fwidth(uv.x),fwidth(uv.y)),soft-uv.y,profile);
}
