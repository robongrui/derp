// Part of the shaders that fog what they draw (lighting.glsl, mist.frag, flat.frag), after
// the camera block, which this reads.
// The fog weather (scene3d/fog.cpp): the thick plain fog Hexen's Darkmere test liked, one colour
// (c.bankColor, the bank's pale grey as daylight shows it) and one half-contrast distance from
// how thick it falls (c.weather.x): 1000 units when light, 320 at its thickest. What is left of a
// point that far off: half at the distance, a quarter at twice it; 1 without the fog weather.
// Smooth by construction (no bank in steps, no sheets, nothing sampled along the way).
// open: how much of the way runs through the open air, 0 to 1. Fog is the open air's: a room's
// air holds less of it (indoorFog). Callers that know the point's side pass the larger of it and
// the eye's (fogWeatherOpen: a view with either end outdoors runs mostly through the fog); the
// others the eye's alone (c.climate.w: the open air round the eye, eased in over two seconds as
// one comes in, weather.cpp's openAirRound).
const float indoorFog=0.45;
float fogWeatherThrough(float distance,float open) {
    if(c.weather.w!=WEATHER_FOG||c.weather.x<=0.0||c.effects.z!=0.0) return 1.0;
    return exp2(-distance*mix(indoorFog,1.0,saturate(open))/mix(1000.0,320.0,saturate(c.weather.x)));
}
float fogWeatherThrough(float distance) {return fogWeatherThrough(distance,c.climate.w);}
