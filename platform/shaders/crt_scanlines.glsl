// CRT scanlines (F4 Graphics > Retro look > Scanlines; PLAN-crt.md, part A): the picture drawn as
// a beam crossing each of DOOM's rows. VGA: 400 lines, as mode 13h double-scanned DOOM's 200 rows
// on a PC monitor, faint. TV: 200 lines, one fat line a row with dark gaps, as a TV or a console.
//
// The beam's profile is Timothy Lottes' crt-lottes (libretro crt/shaders/crt-lottes.slang, public
// domain): a row's weight exp2(hardScan*d*d), d the distance from the row's middle in rows, the
// nearest three rows summed. Unlike crt-lottes, the colour is the pixel's own: rebuilding it from
// 200 rows would blur the full-resolution picture down, and only vertically. And the beam's
// hardness follows the pixel's brightness, as a CRT's beam spreads: dark rows draw thin lines,
// bright ones fat lines that close the gaps. Each pixel keeps its average light (the weight is
// divided by its mean over a line), so the lines move light, they don't take it away.
// Lines follow the HUD's frame (hud: its place in screen uv), so they lie on the status bar's own
// rows; four samples over each screen pixel's height keep 2.7 pixels a line (VGA at 1080p) from
// beating into bands.
float scanBeam(float y,float hard) {   // y: from the middle of a line, in lines
    return exp2(hard*y*y)+exp2(hard*(y-1.0)*(y-1.0))+exp2(hard*(y+1.0)*(y+1.0));
}
// color: as drawn (gamma 2.2, hdr_output.glsl); above: the light over white, linear.
void scanlines(inout vec3 color,inout vec3 above,float lines,vec4 hud) {
    float top=hud.w>0.0?hud.y:0.0,tall=hud.w>0.0?hud.w:1.0;
    float row=(vUV.y-top)/tall*lines;
    float pixel=abs(dFdy(row));   // lines per screen pixel
    float luma=dot(saturate(color),vec3(0.299,0.587,0.114));
    float hard=lines>300.0?mix(-6.0,-2.0,luma):mix(-12.0,-4.0,luma);
    float y=fract(row)-0.5,sum=0.0;
    for(int i=0;i<4;++i) sum+=scanBeam(y+(float(i)-1.5)*0.25*pixel,hard);
    float weight=sum*0.25/sqrt(3.14159265/(-hard*0.69314718));   // mean of exp2(h x^2) over all x
    color=pow(min(pow(saturate(color),vec3(2.2))*weight,vec3(1.0)),vec3(1.0/2.2));
    above*=weight;
}
