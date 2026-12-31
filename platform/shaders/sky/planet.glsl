// A painted planet drawn as a real body (scene3d/sky_planet.cpp, F4 Planets): a sphere, a thin
// ring with a gap and a moon at infinity, in the painting's own texels, lit by one sun nobody
// sees. Its shadow crosses the rings, the rings band it with theirs, and with the sun behind it
// the air round its edge and the ring's ice burn (forward scattering). The painted planet and
// moon are filled over with the sky beside them first.
//
// c.skyPlanet: [0] disc centre (column, row) and radii in texels; [1] ring normal (x right,
// y up, z toward the eye) and outer radius; [2] the sun's way and strength (0: no planet);
// [3] the moon's centre and radius, the fill's donor shift in columns; [4] the planet's colour
// and the ring's inner radius; [5] the halo's colour and the fill's radius (planet radii).
// c.skyRows.zw: where the painted moon stands.
bool planetOn() {return c.skyPlanet[2].w>0.0;}
float planetWrap(float d) {return d-1024.0*floor((d+512.0)/1024.0);}

// The painting with its own planet and moon taken out: the sky a few hundred texels along.
vec3 planetFill(vec2 uv,vec3 color,bool filtered) {
    vec4 p=c.skyPlanet[0];
    float r=length(vec2(planetWrap(uv.x-p.x)/p.z,(uv.y-p.y)/p.w));
    float m=c.skyPlanet[3].z>0.0?length(vec2(planetWrap(uv.x-c.skyRows.z),uv.y-c.skyRows.w))/c.skyPlanet[3].z:100.0;
    float fill=max(1.0-smoothstep(c.skyPlanet[5].w*0.75,c.skyPlanet[5].w,r),1.0-smoothstep(1.8,2.4,m));
    if(fill<=0.0)return color;
    vec3 donor=indexed(image,palette,vec2(uv.x+c.skyPlanet[3].w,uv.y),filtered,true).rgb;
    return mix(color,donor,fill);
}

// The ring's ice by radius: two bands either side of a dark gap, fine ringlets, soft edges.
float ringDensity(float rr) {
    if(c.skyPlanet[1].w<=c.skyPlanet[4].w)return 0.0;   // no ring (BTSX E2's red planet)
    float x=(rr-c.skyPlanet[4].w)/(c.skyPlanet[1].w-c.skyPlanet[4].w);
    if(x<=0.0||x>=1.0)return 0.0;
    float edges=smoothstep(0.0,0.06,x)*(1.0-smoothstep(0.9,1.0,x));
    float gap=1.0-0.9*(1.0-smoothstep(0.015,0.05,abs(x-0.64)));
    float lets=0.72+0.28*sin(x*71.0)*sin(x*23.0+1.0);
    return 0.8*edges*gap*lets;
}

// Rock, not gas (the art paints a moon-like body): at a point p of the unit sphere, how bright its
// ground is under light L. Dark plains from broad noise, and craters (the nearest of a 3D cell's
// points, two sizes): a dark bowl, its far wall lit and its near wall shaded, a bright rim.
float planetCraters(vec3 p,vec3 L,float cells,float seed) {
    vec3 q=p*cells,i=floor(q);
    float best=1e9;vec3 centre=vec3(0);float radius=0.0;
    for(int z=-1;z<=1;++z)for(int y=-1;y<=1;++y)for(int x=-1;x<=1;++x) {
        vec3 cell=i+vec3(x,y,z);
        vec3 at=cell+vec3(spaceHash(cell+seed),spaceHash(cell+seed+11.0),spaceHash(cell+seed+23.0));
        float dist=length(q-at);
        if(dist<best){best=dist;centre=at;radius=0.18+0.3*spaceHash(cell+seed+37.0);}
    }
    if(best>radius*1.25)return 1.0;
    float inside=1.0-smoothstep(radius*0.75,radius,best);
    float rim=smoothstep(radius*0.8,radius,best)*(1.0-smoothstep(radius,radius*1.25,best));
    float facing=dot(normalize(q-centre+1e-4),L);   // > 0: the wall the sun shines into
    return 1.0-0.18*inside-0.22*inside*facing+0.25*rim*saturate(-facing+0.3);
}
float planetRock(vec3 p,vec3 L,float seed) {
    float plains=smoothstep(-0.15,0.25,spaceFbm(p*2.2+seed,4));
    float ground=mix(0.62,1.08,plains)*(0.92+0.16*spaceFbm(p*9.0+seed,3));
    return ground*planetCraters(p,L,4.0,seed)*mix(1.0,planetCraters(p,L,11.0,seed+5.0),0.45);   // small ones faint: seen from far off
}

// One sphere of radius 1 at d (x right, y up): its colour and how much of the pixel it covers.
// seed: its own ground; ringed: whether the ring shades it.
vec4 planetBody(vec2 d,float aa,vec3 albedo,float seed,bool ringed) {
    float r=length(d);
    float cover=1.0-smoothstep(1.0-aa,1.0+aa,r);
    if(cover<=0.0)return vec4(0);
    vec3 L=c.skyPlanet[2].xyz;float sun=c.skyPlanet[2].w;
    float z=sqrt(max(1.0-r*r,0.0));
    vec3 N=vec3(d,z);
    float band=planetRock(N,c.skyPlanet[2].xyz,seed);
    float ndl=dot(N,L);
    float lit=max(ndl,0.0)*smoothstep(-0.05,0.2,ndl);
    float shade=1.0;
    if(ringed) {
        vec3 nR=c.skyPlanet[1].xyz;
        float across=dot(L,nR);
        if(abs(across)>1e-3) {
            float t=-dot(N,nR)/across;
            if(t>0.0)shade=1.0-0.85*ringDensity(length(N+t*L));
        }
    }
    float limb=mix(0.8,1.0,sqrt(z));   // rock keeps its brightness out to the edge
    vec3 col=albedo*band*(lit*sun*shade*limb*1.7+0.07*limb);   // the nebula barely lifts its dark side: nearly black
    // The air at its edge, lit through from behind. The big one glows there even half lit, as
    // painted; the moon only once the sun is behind it.
    float back=max(pow(saturate(-L.z),3.0),ringed?0.35:0.0);
    if(ringed)col+=c.skyPlanet[5].rgb*sun*back*exp(-(1.0-r)/0.03)*0.7;   // the moon gets a crescent instead (skyPlanetOver)
    return vec4(col,cover);
}

// The glow round a body's edge: sharp and burning with the sun behind it, a soft haze always.
// glow: how much it burns whatever the sun's place (the big planet's painted backlight).
vec3 planetHalo(vec2 d,float scale,float glow) {
    float r=length(d);
    if(r<=1.0)return vec3(0);
    vec3 L=c.skyPlanet[2].xyz;float sun=c.skyPlanet[2].w;
    float back=max(pow(saturate(-L.z),3.0),glow);
    float toward=r>0.0?dot(d/r,normalize(L.xy+vec2(1e-4)))*0.5+0.5:0.5;
    float side=mix(0.35+0.65*toward,1.0,back);
    return c.skyPlanet[5].rgb*sun*scale*side*(back*0.8*exp(-(r-1.0)/0.045)+(0.25+0.3*back)*exp(-(r-1.0)/0.45));
}

// How total the eclipse is: 0 with the sun clear of the planet, 1 straight behind it.
float planetEclipse() {return smoothstep(0.86,0.995,-c.skyPlanet[2].z);}
float planetTic() {return floor(cloudSeconds()*35.0);}
// The eclipse (user's reference): a band of fire hugging the black body, yellow at the limb going
// orange outward, short flame wisps licking off it and flickering a few times a second, a soft
// glow round it. No long rays, and no fire leaking down from it (user: "we are not in Dark Souls").
vec3 planetEclipseLight(vec2 d,float aa,float e) {
    float r=length(d);
    if(r<1.0-aa)return vec3(0);
    float a=atan(d.y,d.x);
    float t=planetTic()*0.5;   // every other tic
    float out1=max(r-1.0,0.0);
    vec3 yellow=vec3(1.0,0.78,0.3),orange=vec3(1.0,0.42,0.08);
    vec3 col=vec3(0);
    // The band: bright at the limb, gone within a tenth of a radius.
    float band=smoothstep(1.0-aa,1.0+aa,r)*exp(-out1/0.04);
    col+=mix(orange,yellow,exp(-out1/0.025))*band*1.3;
    // Flame wisps: fine streaks along the radius, broken and flickering, out to a quarter radius.
    float wisp=spaceFbm(vec3(cos(a)*38.0,sin(a)*38.0,out1*7.0-t*0.09),4);
    wisp=pow(saturate(0.45+wisp*1.6),3.0);
    col+=mix(orange,yellow,exp(-out1/0.06))*wisp*exp(-out1/0.1)*0.9*step(1.0,r);
    // The glow round it.
    col+=orange*exp(-out1/0.3)*0.28*step(1.0,r);
    return col*e;
}
// Where the sun stands, in the planet's units (its radii, x right, y up): the way the planet is
// lit from, as far from its centre as the sun is seen from it (180 degrees less the phase).
vec2 planetSunAt() {
    vec3 L=c.skyPlanet[2].xyz;vec4 p=c.skyPlanet[0];
    float apart=(3.14159265-acos(clamp(L.z,-1.0,1.0)))*1024.0/6.2831853;   // in texels
    return normalize(L.xy+vec2(1e-5))*apart/vec2(p.z,p.w);
}
// The one sun: a small warm disc and its glare where it stands clear of the planet (drawn under the
// planet, which hides it as it goes behind); straddling the planet's edge, the diamond ring instead.
vec3 planetSun(vec2 d,vec2 perPixel) {
    vec2 s=planetSunAt();
    float apart=length(s);
    if(apart<0.9)return vec3(0);   // behind the planet
    vec2 q=(d-s)*vec2(c.skyPlanet[0].z,c.skyPlanet[0].w)/1024.0*6.2831853;   // radians off the sun
    float a=length(q),px=max(fwidth(a),1e-5);
    float disc=1.0-smoothstep(0.009-px,0.009+px*1.5,a);
    vec3 warm=vec3(1.0,0.82,0.6);
    float clear=smoothstep(0.95,1.25,apart);   // half hidden at the edge: the diamond ring takes over
    return (warm*3.2*disc+warm*(exp(-a/0.02)*0.7+exp(-a/0.12)*0.22)+vec3(1.0,0.55,0.25)*exp(-a/0.6)*0.15)*clear;
}
// The diamond ring: the last of the sun through a notch in the rim, while the sun straddles the edge.
vec3 planetDiamond(vec2 d,vec2 perPixel) {
    vec2 s=planetSunAt();
    float apart=length(s);
    float show=smoothstep(0.85,1.0,apart)*(1.0-smoothstep(1.1,1.3,apart));
    if(show<=0.0)return vec3(0);
    vec2 at=normalize(s)*1.01;
    vec2 q=(d-at)/max(perPixel,vec2(1e-4));   // in pixels
    float core=exp(-dot(q,q)/9.0);
    float spikes=exp(-abs(q.y)/1.2)*exp(-abs(q.x)/40.0)+exp(-abs(q.x)/1.2)*exp(-abs(q.y)/40.0);
    float halo=exp(-length(q)/18.0);
    return vec3(1.0,0.8,0.55)*(core*3.0+spikes*0.5+halo*0.3)*show;
}

// E2's red planet by the view's own direction, a true circle however high it stands: in the
// painting's texels a disc reaching 53 degrees up came out flattened over its top, where the rows
// crowd. Its middle where the painting puts it, its angular radius the painted disc's mean.
vec2 planetByRay(vec3 ray) {
    vec4 p=c.skyPlanet[0];float h=float(textureSize(image,0).y);
    float py=-p.x*6.2831853/1024.0,pe=atan((c.skyRows.x*h-p.y)/(c.skyRows.y*h));
    vec3 P=vec3(cos(pe)*cos(py),cos(pe)*sin(py),sin(pe));
    vec3 R=vec3(sin(py),-cos(py),0.0),U=vec3(-sin(pe)*cos(py),-sin(pe)*sin(py),cos(pe));
    float z=dot(ray,P);
    if(z<=0.05)return vec2(100.0);
    float across=0.5*(p.z*6.2831853/1024.0*cos(pe)+p.w/(c.skyRows.y*h)*cos(pe)*cos(pe));   // radians
    // The world is drawn 1.2 times taller than wide (Doom's pixels, scene.cpp's projection): a true
    // circle in the sky stood on screen as an egg. Round on screen, as painted.
    return vec2(dot(ray,R),dot(ray,U)*1.2)/z/tan(across);
}
// E2's red planet, looming as painted: no sunlit face, the light behind it. A charcoal body of churning
// storm, blood red only in its thickest cloud, slowly turning (tic-stepped);
// black toward its edge, then a thin ring of fire round it, and a red haze bleeding off it into the
// sky. (The lit, cratered moon it was before read as a happy little thing.)
vec3 planetLooming(vec3 color,vec2 d,float aa) {
    float r=length(d);
    float out1=max(r-1.0,0.0);
    float t=planetTic();
    // The haze round it, wide and dark red, deeper close in.
    vec3 col=color+vec3(0.5,0.035,0.02)*(exp(-out1/0.6)*0.28+exp(-out1/0.15)*0.3)*step(1.0,r);
    float cover=1.0-smoothstep(1.0-aa,1.0+aa,r);
    if(cover>0.0) {
        float z=sqrt(max(1.0-r*r,0.0));
        float turn=t*0.00012;   // radians a tic
        vec3 N=vec3(d.x*cos(turn)+z*sin(turn),d.y,-d.x*sin(turn)+z*cos(turn));
        // Storm: noise warped by noise, its bands pulled round the body.
        float drift=t*0.0004;
        vec3 w=vec3(spaceFbm(N*2.4+vec3(drift,0,0),4),spaceFbm(N*2.4+vec3(5.2,drift,1.3),4),0.0);
        float storm=spaceFbm(vec3(N.x*3.2,N.y*5.0,N.z*3.2)+vec3(w.xy*1.8,drift),5);
        float cloud=smoothstep(-0.3,0.45,storm);
        // Charcoal, its own grain in it, blood red only where the cloud is thickest.
        float grain=0.6+0.4*smoothstep(-0.4,0.4,spaceFbm(N*7.0+vec3(w.xy,9.0),3));
        vec3 body=vec3(0.03,0.026,0.026)*grain;
        body=mix(body,vec3(0.2,0.018,0.012),smoothstep(0.45,0.95,cloud)*0.85);
        // Black toward the edge (the painting's dark band inside the fire), lit back up by the fire at the very rim.
        float edge=1.0-r;
        body*=mix(0.15,1.0,smoothstep(0.03,0.3,edge));
        body+=vec3(1.0,0.3,0.05)*exp(-edge/0.035)*0.45;
        col=mix(col,body,cover);
    }
    // The ring of fire hugging the edge: orange, a hotter thread at its heart.
    float fire=exp(-abs(r-0.995)/0.012);
    col+=(vec3(1.0,0.42,0.08)*fire*1.1+vec3(1.0,0.75,0.35)*exp(-abs(r-0.995)/0.004)*0.6)*(0.9+0.1*spaceHash(vec3(floor(atan(d.y,d.x)*40.0),t,7.0)));
    return col;
}
vec3 skyPlanetOver(vec2 uv,vec3 ray,vec3 color) {
    vec4 p=c.skyPlanet[0];
    // Under E2's ridge (sky/ridge.glsl): no sun to draw, and the planet by direction.
    bool ridged=c.skyRidge[0].w>0.0;
    vec2 d=ridged?planetByRay(ray):vec2(planetWrap(uv.x-p.x)/p.z,-(uv.y-p.y)/p.w);
    vec2 perPixel=vec2(fwidth(d.x),fwidth(d.y));
    if(ridged) {
        if(dot(d,d)>64.0)return color;
        return planetLooming(color,d,max(2.2*(perPixel.x+perPixel.y),4e-3));
    }
    vec3 sunLight=ridged?vec3(0):planetSun(d,perPixel);
    // Nothing else of it reaches past 8 radii (the eclipse's glow and rays fade out by then), 4 round the moon.
    if(dot(d,d)>64.0) {
        vec4 m=c.skyPlanet[3];
        vec2 dm=m.z>0.0?vec2(planetWrap(uv.x-m.x),-(uv.y-m.y))/m.z:vec2(100.0);
        if(dot(dm,dm)>16.0)return color+sunLight;
    }
    vec3 L=c.skyPlanet[2].xyz;float sun=c.skyPlanet[2].w;
    vec3 nR=c.skyPlanet[1].xyz;
    float aa=max(2.2*(fwidth(d.x)+fwidth(d.y)),4e-3);   // a couple of pixels of edge: seen through air, never cut clean
    float r=length(d);
    vec3 col=color+planetHalo(d,1.0,0.35)+sunLight;
    // The ring where the line of sight crosses its plane.
    vec3 Q=vec3(d,-(nR.x*d.x+nR.y*d.y)/nR.z);
    float density=ringDensity(length(Q));
    vec3 ring=vec3(0);
    if(density>0.0) {
        float lit=dot(nR,L),seen=nR.z;
        vec3 ice=vec3(0.85,0.55,0.32);
        float back=pow(saturate(-L.z),3.0);
        // Lit on the face we see: what it reflects. Lit on the other: what comes through it.
        ring=lit*seen>0.0?ice*abs(lit)*sun*1.4:c.skyPlanet[5].rgb*sun*(0.25+0.85*back)*(1.0-0.5*density);
        ring+=ice*0.15+c.skyPlanet[5].rgb*sun*0.3;   // the nebula's own light on it, and its dust's glow
        float b=dot(Q,L),inside=b*b-(dot(Q,Q)-1.0);
        if(inside>0.0&&-b+sqrt(inside)>0.0)ring*=0.06;   // in the planet's shadow
    }
    float zs=sqrt(max(1.0-r*r,0.0));
    float eclipse=planetEclipse();
    vec4 body=planetBody(d,aa,c.skyPlanet[4].rgb,3.0,true);
    // In eclipse the body is a dark charcoal, a little blue, faintly streaked inside its rim: a body
    // you can see, not a hole.
    if(eclipse>0.0) {
        float rim=smoothstep(0.75,0.98,r)*(0.5+0.5*spaceFbm(vec3(d*6.0,1.0),3));
        vec3 charcoal=vec3(0.012,0.012,0.016)+vec3(0.03,0.032,0.04)*rim;   // nearly black (grey read as paint)
        body.rgb=mix(body.rgb,charcoal,eclipse);
    }

    col=mix(col,ring,density*(1.0-body.a));            // the ring beside and behind it
    col=mix(col,body.rgb,body.a);
    col=mix(col,ring,density*body.a*step(zs,Q.z));     // and in front of it
    if(eclipse>0.0)col+=planetEclipseLight(d,aa,eclipse)*(1.0-body.a);
    if(!ridged)col+=planetDiamond(d,perPixel);
    // The dust round the ring glows a little, as painted: a soft haze off its edges in the halo's
    // colour, hidden where the planet stands in front of it.
    float rr=length(Q),off=max(max(c.skyPlanet[4].w-rr,rr-c.skyPlanet[1].w),0.0);
    float haze=exp(-off/0.1)*(0.5+0.5*density);
    col+=c.skyPlanet[5].rgb*sun*0.16*haze*(1.0-body.a*step(Q.z,zs));
    // The moon, with its own glow.
    vec4 m=c.skyPlanet[3];
    if(m.z<=0.0)return col;   // no moon
    vec2 dm=vec2(planetWrap(uv.x-m.x),-(uv.y-m.y))/m.z;
    vec4 moon=planetBody(dm,max(2.2*(fwidth(dm.x)+fwidth(dm.y)),4e-3),vec3(0.33,0.16,0.09),17.0,false);
    col=mix(col,moon.rgb,moon.a);
    // No corona for the moon, nothing stands behind it: in eclipse the planet's fire lights its edge
    // that faces the planet instead, a thin warm crescent on its face.
    {
        float rm=length(dm);
        vec2 toPlanet=normalize(vec2(planetWrap(p.x-m.x),-(p.y-m.y)));
        float facing=saturate(dot(dm/max(rm,1e-4),toPlanet));
        float edge=smoothstep(0.84,0.96,rm)*(1.0-smoothstep(0.98,1.0,rm));
        col+=vec3(1.0,0.55,0.18)*edge*facing*facing*planetEclipse()*0.9;
    }
    return col;
}
