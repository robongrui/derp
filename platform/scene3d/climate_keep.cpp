/* Keep this weather (bindings: Keep this weather, Map's weather back). The first writes F4's
   climate as it shows on this map (Weather, Amount, Time of day, Temperature, Wind, Wind from;
   under Random, this map's roll) into the player's derpinfo.txt (derp_info_file.c) as the map's
   own, and sets those F4 rows back to Map's own: the map keeps the look, every other map is its
   own again. The second takes this map's climate lines out of the file again (the sun's stay:
   Sun back has those). Only the lines it writes are touched; the rest of the file stays as the
   player left it. climateLines is shared with the dev tools' authoring (devtools/authoring.cpp),
   which writes the same lines into the game's authored files. */
#include "internal.h"

namespace doom3d {
namespace {
const char *const climateKeys[]={"weather","weatheramount","time","temperature","wind","windamount"};

void say(const char *text) {
    static char message[96];
    snprintf(message,sizeof message,"%s",text);
    players[consoleplayer].message=message;
    printf("%s\n",message);fflush(stdout);
}

// The map's DERPINFO read anew, and what hangs on it: the sun (its hour and heat), the wind.
void readAgain() {
    DerpInfo_Level(DerpInfo_MapName);
    mapInfoAgain();sunPlaceAgain();windNewLevel();
}
}

// F4's climate on this map as DERPINFO lines: only the rows not on Map's own (under Random,
// all of this map's roll). Where a picked weather made the map's own wind give way (a sandstorm
// in still air, fog in a gale: climateWindSpeed), the wind it blows at now goes in too, so the
// map looks the same once F4 is Map's own again.
std::vector<std::pair<std::string,std::string>> climateLines() {
    std::vector<std::pair<std::string,std::string>> lines;
    char value[32];
    Climate c=climateNow();
    bool random=settings.weather==weatherRandom;
    static const char *const kinds[]={"none","rain","snow","nukage","sand","ash","fog","dryice","firestorm"};
    if(c.weather!=1) {int kind=c.weather<=0?0:c.weather-1;if(kind<WEATHER_KINDS)lines.push_back({"weather",kinds[kind]});}
    // How hard it falls (not under a clear sky: nothing falls).
    if(c.weather!=0&&c.fallAmount>=1&&c.fallAmount<=4) {snprintf(value,sizeof value,"%g",c.fallAmount/4.0);lines.push_back({"weatheramount",value});}
    // climateNow folds the map's own hour and heat in: only what F4 (or Random) picked.
    if((random||settings.timeOfDay!=TIME_OWN)&&c.timeOfDay>TIME_OWN&&c.timeOfDay<=TIME_NIGHT)lines.push_back({"time",DerpInfo_TimeName(c.timeOfDay)});
    if((random||settings.temperature!=climateOwn)&&c.temperature!=climateOwn) {snprintf(value,sizeof value,"%d",c.temperature);lines.push_back({"temperature",value});}
    // climate.cpp's speeds against windamount's gale (2 x 115 units a second).
    static const char *const amounts[]={"","0","0.5","0.75","1"};
    if(c.wind>WIND_OWN&&c.wind<=WIND_GALE)lines.push_back({"windamount",amounts[c.wind]});
    else if(c.weather>=2&&Game_HasEffect(GAME_EFFECT_WIND)) {snprintf(value,sizeof value,"%.2g",windAmount());lines.push_back({"windamount",value});}
    if(c.windFrom>=1&&c.windFrom<=8) {
        float to=std::fmod(90-45.0f*(c.windFrom-1)+180+720,360.0f);   // climateWindHeading: where it blows to
        snprintf(value,sizeof value,"%.0f",to);lines.push_back({"wind",value});
    }
    return lines;
}
}
using namespace doom3d;

void I_Render3DKeepClimate(int back) {
    if(gamestate!=GS_LEVEL||!DerpInfo_MapName[0])return;
    char text[96];
    int had=0,any=0;
    if(back) {
        for(const char *key:climateKeys) {
            if(!DerpInfo_FileSet(DERPINFO_PLAYER_FILE,DerpInfo_MapName,key,nullptr,&had)) {say("couldn't write " DERPINFO_PLAYER_FILE);return;}
            any|=had;
        }
        snprintf(text,sizeof text,any?"%s: the map's own weather again":"%s: no weather kept for this map",DerpInfo_MapName);
        say(text);
        if(any)readAgain();
        return;
    }
    if(Game_Phobos()||Game_UnderSea()) {say("no weather here to keep");return;}
    auto lines=climateLines();
    if(lines.empty()) {say("nothing to keep: F4's weather is on Map's own");return;}
    // Lines kept before that F4 leaves to the map stay: they are the map's own, and show now.
    for(const auto &line:lines) {
        if(!DerpInfo_FileSet(DERPINFO_PLAYER_FILE,DerpInfo_MapName,line.first.c_str(),line.second.c_str(),&had)) {say("couldn't write " DERPINFO_PLAYER_FILE);return;}
        printf("  %s: %s = %s\n",DerpInfo_MapName,line.first.c_str(),line.second.c_str());
    }
    settings.weather=1;settings.fallAmount=0;settings.timeOfDay=TIME_OWN;
    settings.temperature=climateOwn;settings.wind=WIND_OWN;settings.windFrom=0;
    readAgain();
    settingsChanged();
    snprintf(text,sizeof text,"%s: weather kept (F4 on Map's own)",DerpInfo_MapName);
    say(text);
}
