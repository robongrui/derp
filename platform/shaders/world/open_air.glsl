// The open air along the view, for the air's fog (lighting.glsl's fogAlong):
// how much of the way from the eye to a point runs under the sky, 0 indoors
// to 1 out in it, so the fog lies thicker in the rooms and thinner outdoors
// with no switch at the door. Never by where the player stands: one step under
// a porch's roof changed the whole view's fog at once. Four points along the
// way read the sky bake's share at their map cell (how much sky the floor
// there sees: the floor bounce's alpha, bake.glsl's unpackAmbient), half the
// sky or more counting as open air, so porches and the ground by a window
// fade between. A window across a yard is mostly yard. Without the sky bake
// (c.air.y 0), the cells' sectors: under the sky or under a porch's roof
// (wear.glsl's sectorOpenAir).
// Part of world.frag, which declares the resources these read.
float openAlong(vec3 end) {
    if(c.map.z<=0.0) return 0.0;
    ivec2 seamSize=textureSize(seams,0),lightSize=textureSize(flatLight,0),layer=max(lightSize/ivec2(1,4),ivec2(1));
    float open=0.0;
    for(int i=0;i<4;++i) {
        vec2 at=mix(c.eye.xy,end.xy,(float(i)+0.5)/4.0);
        ivec2 cell=ivec2(floor((at-c.map.xy)*c.map.z));
        if(c.air.y>0.0) {
            float sky=unpackAmbient(texelFetch(flatLight,clamp(cell,ivec2(0),layer-1)+ivec2(0,2*layer.y),0).a).x;
            open+=saturate(sky*2.0);
        } else {
            uint own=uint(round(texelFetch(seams,clamp(cell,ivec2(0),seamSize-1),0).x*65535.0));
            if(own!=0xFFFFu&&(sectorInfo[own].w>0.0||sectorOpenAir(own))) open+=1.0;
        }
    }
    return open/4.0;
}
