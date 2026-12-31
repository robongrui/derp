#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "d_event.h"
#include "i_system.h"
#include "i_video.h"
#include "m_argv.h"
#include "v_video.h"
#include "w_wad.h"
#include "z_zone.h"
#include "game_profile.h"
#include "bindings.h"
#include "i_gamepad.h"
#include "slow_motion.h"
#include "i_music.h"
#include <SDL3/SDL.h>
#ifdef DOOM_RENDER3D
#include "i_render3d.h"
static boolean accel;
#endif

static SDL_Window *window;
static SDL_Renderer *renderer;
static SDL_Texture *texture;
static uint32_t palette[256], pixels[SCREENWIDTH * SCREENHEIGHT];
static int buttons, keys[SDL_SCANCODE_COUNT];
static boolean captured;
#ifdef DOOM_RENDER3D
/* Mouse motion held for I_LatchMouse, and when it last ran (SDL ticks). */
static int heldDx;
static float heldDy;
static Uint64 latchedAt;
#endif
extern boolean menuactive;
extern boolean paused;

/* The key as its label reads in the user's keyboard layout, given as the
   key a US keyboard has there: AZERTY's A key comes back as SDL_SCANCODE_A,
   though it sits where QWERTY has Q. */
static SDL_Scancode labelled(SDL_Scancode scan, SDL_Keycode key)
{
    if (key >= 'a' && key <= 'z') return SDL_SCANCODE_A + (key - 'a');
    if (key >= '1' && key <= '9') return SDL_SCANCODE_1 + (key - '1');
    if (key == '0') return SDL_SCANCODE_0;
    return scan;
}

/* While the game reads typed text (menus, prompts, save names, chat), keys
   give what their labels say; while playing they keep their place on the
   keyboard, so the controls sit under the same fingers on any layout. */
static int translate(SDL_Scancode key, SDL_Keycode typed)
{
    if (typed > ' ' && typed < 127 && Game_TakesText())
        return typed;
    switch (key)
    {
        case SDL_SCANCODE_LEFT: return KEY_LEFTARROW;
        case SDL_SCANCODE_RIGHT: return KEY_RIGHTARROW;
        case SDL_SCANCODE_UP: return KEY_UPARROW;
        case SDL_SCANCODE_DOWN: return KEY_DOWNARROW;
        case SDL_SCANCODE_ESCAPE: return KEY_ESCAPE;
        case SDL_SCANCODE_RETURN: return KEY_ENTER;
        case SDL_SCANCODE_TAB: return KEY_TAB;
        case SDL_SCANCODE_BACKSPACE: return KEY_BACKSPACE;
        case SDL_SCANCODE_DELETE: return KEY_BACKSPACE;
        case SDL_SCANCODE_PAUSE: return KEY_PAUSE;
        case SDL_SCANCODE_LSHIFT: case SDL_SCANCODE_RSHIFT: return KEY_RSHIFT;
        case SDL_SCANCODE_LCTRL: case SDL_SCANCODE_RCTRL: return KEY_RCTRL;
        case SDL_SCANCODE_LALT: case SDL_SCANCODE_RALT: return KEY_RALT;
        case SDL_SCANCODE_EQUALS: return KEY_EQUALS;
        case SDL_SCANCODE_MINUS: return KEY_MINUS;
        case SDL_SCANCODE_SPACE: return ' ';
        default:
            if (key >= SDL_SCANCODE_A && key <= SDL_SCANCODE_Z)
                return 'a' + key - SDL_SCANCODE_A;
            if (key >= SDL_SCANCODE_1 && key <= SDL_SCANCODE_9)
                return '1' + key - SDL_SCANCODE_1;
            if (key == SDL_SCANCODE_0) return '0';
            if (key >= SDL_SCANCODE_F1 && key <= SDL_SCANCODE_F10)
                return KEY_F1 + key - SDL_SCANCODE_F1;
            if (key == SDL_SCANCODE_F11) return KEY_F11;
            if (key == SDL_SCANCODE_F12) return KEY_F12;
            if (key == SDL_SCANCODE_COMMA) return ',';
            if (key == SDL_SCANCODE_PERIOD) return '.';
            if (key == SDL_SCANCODE_LEFTBRACKET) return '[';
            if (key == SDL_SCANCODE_RIGHTBRACKET) return ']';
            if (key == SDL_SCANCODE_SEMICOLON) return ';';
            if (key == SDL_SCANCODE_APOSTROPHE) return '\'';
            if (key == SDL_SCANCODE_SLASH) return '/';
            if (key == SDL_SCANCODE_BACKSLASH) return '\\';
            if (key == SDL_SCANCODE_GRAVE) return '`';
            return 0;
    }
}

#ifdef DOOM_DEVTOOLS
/* Local dev tools (devtools/) may hold the player still: they drop or empty what the game
   would play with (null: the mouse's look) and pass what the menus need. */
boolean devInputHeld(event_t *event);
#endif

static void post(evtype_t type, int a, int b, int c)
{
    event_t event = { type, a, b, c };
#ifdef DOOM_DEVTOOLS
    if (devInputHeld(&event)) return;
#endif
    D_PostEvent(&event);
}
void I_PostInput(int type, int data1, int data2, int data3) { post((evtype_t)type, data1, data2, data3); }

static void capture_mouse(boolean value)
{
    if (value != captured)
    {
        SDL_SetWindowRelativeMouseMode(window, value);
        captured = value;
    }
}

/* Lets go of every key, mouse button and pad button held, as if released. */
static void release_all(void)
{
    for (int i = 0; i < SDL_SCANCODE_COUNT; ++i)
        if (keys[i]) { post(ev_keyup, keys[i], 0, 0); keys[i] = 0; }
    buttons = 0;
    post(ev_mouse, 0, 0, 0);
    I_GamepadReleaseAll();
}

void I_OpenSettingsPanel(void)
{
#ifdef DOOM_RENDER3D
    if (!accel) return;
    capture_mouse(false);
    release_all();
    I_Render3DSettings();
#endif
}

/* The platform's own bound keys (bindings.h): what the keyboard and the
   pad press alike. */
int I_PlatformAction(int role)
{
    switch (role)
    {
    case GAME_ACTION_FULLSCREEN:
        SDL_SetWindowFullscreen(window, !(SDL_GetWindowFlags(window) & SDL_WINDOW_FULLSCREEN));
        return 1;
    case GAME_ACTION_SLOW_MOTION:
        return SlowMotion_Toggle();
#ifdef DOOM_RENDER3D
    case GAME_ACTION_FLASHLIGHT:
        if (accel && I_Render3DIsAccelerated() && gamestate == GS_LEVEL && !menuactive && !paused)
            I_Render3DToggleFlashlight();
        return 1;
    case GAME_ACTION_CENTER_VIEW:
        if (accel && gamestate == GS_LEVEL && !menuactive && !paused) I_Render3DCenterView();
        return 1;
    /* In a menu (a yes/no question's Y) the key is the game's. */
    case GAME_ACTION_SUN_AIM:
    case GAME_ACTION_SUN_BACK:
        if (!accel || !I_Render3DIsAccelerated() || gamestate != GS_LEVEL || menuactive || paused) return 0;
        I_Render3DSunAim(role == GAME_ACTION_SUN_BACK);
        return 1;
    /* Not while chat or a prompt takes the letters. */
    case GAME_ACTION_KEEP_CLIMATE:
    case GAME_ACTION_CLIMATE_BACK:
        if (!accel || !I_Render3DIsAccelerated() || gamestate != GS_LEVEL || menuactive || paused || Game_TakesText()) return 0;
        I_Render3DKeepClimate(role == GAME_ACTION_CLIMATE_BACK);
        return 1;
    case GAME_ACTION_STATS:
        if (!accel || !I_Render3DIsAccelerated()) return 0;
        I_Render3DCycleStats();
        return 1;
    case GAME_ACTION_SCREENSHOT:
        if (!accel) return 0;
        I_Render3DScreenshot();
        return 1;
#endif
    }
    return 0;
}

static int mouse_button(int button)
{
    return button == SDL_BUTTON_LEFT ? 0 : button == SDL_BUTTON_RIGHT ? 1 : button == SDL_BUTTON_MIDDLE ? 2
         : button == SDL_BUTTON_X1 ? 3 : button == SDL_BUTTON_X2 ? 4 : -1;
}

#if !defined(__APPLE__) && !defined(_WIN32)
// The Mac app and the Windows program carry their icon; on Linux it sits
// beside the program as play-derp.png.
static void set_window_icon(void)
{
    const char *folder = SDL_GetBasePath();
    char *path = NULL;
    if (!folder || SDL_asprintf(&path, "%splay-derp.png", folder) < 0) return;
    SDL_Surface *icon = SDL_LoadPNG(path);
    SDL_free(path);
    if (!icon) return;
    SDL_SetWindowIcon(window, icon);
    SDL_DestroySurface(icon);
}
#endif

void I_InitGraphics(void)
{
    if (!SDL_InitSubSystem(SDL_INIT_VIDEO))
        I_Error("Could not initialize graphics: %s", SDL_GetError());
    int width = 1280, height = 800;
    int arg = M_CheckParm("-width");
    if (arg && arg + 1 < myargc) width = atoi(myargv[arg + 1]);
    arg = M_CheckParm("-height");
    if (arg && arg + 1 < myargc) height = atoi(myargv[arg + 1]);
    if (width < 320 || width > 8192 || height < 240 || height > 8192)
        I_Error("Window dimensions must be between 320x240 and 8192x8192");
    SDL_WindowFlags flags = SDL_WINDOW_RESIZABLE | SDL_WINDOW_HIGH_PIXEL_DENSITY;
    // Render checks draw off screen: no window comes up over the user's work
    // (-hidden: the same for any other run that nobody watches, the timing tests' say.)
    // -renderwindow keeps a render check's window shown: a timing run that needs the swapchain,
    // its vsync and frame limit, and ends by itself at -rendertic.
    if ((M_CheckParm("-rendercheck") && !M_CheckParm("-renderwindow")) || M_CheckParm("-hidden")) flags |= SDL_WINDOW_HIDDEN;
    char title[128];
    snprintf(title, sizeof(title), "%s — Esc: menu · F11: fullscreen · Cmd-Q: quit", Game_Title());
    window = SDL_CreateWindow(title, width, height, flags);
    if (!window)
        I_Error("Could not open the game window: %s", SDL_GetError());
    SDL_SetWindowMinimumSize(window, 320, 240);
#if !defined(__APPLE__) && !defined(_WIN32)
    set_window_icon();
#endif
#ifdef DOOM_RENDER3D
    accel = I_Render3DInit(window);
#endif
    if (
#ifdef DOOM_RENDER3D
        !accel
#else
        true
#endif
    )
    {
        renderer = SDL_CreateRenderer(window, NULL);
        if (!renderer) I_Error("Could not create renderer: %s", SDL_GetError());
        SDL_SetRenderLogicalPresentation(renderer, 320, 240, SDL_LOGICAL_PRESENTATION_LETTERBOX);
        SDL_SetRenderVSync(renderer, 1);
        texture = SDL_CreateTexture(renderer, SDL_PIXELFORMAT_ARGB8888,
                                   SDL_TEXTUREACCESS_STREAMING, SCREENWIDTH, SCREENHEIGHT);
        if (!texture) I_Error("Could not create the game image: %s", SDL_GetError());
        SDL_SetTextureScaleMode(texture, SDL_SCALEMODE_NEAREST);
    }
    /* On a Steam Deck the game fills the screen (-window keeps a window). */
    if (M_CheckParm("-fullscreen") || (I_GamepadSteamDeck() && !M_CheckParm("-window") && !M_CheckParm("-rendercheck")))
        SDL_SetWindowFullscreen(window, true);
    I_GamepadInit();
}

void I_ShutdownGraphics(void)
{
    I_GamepadShutdown();
#ifdef DOOM_RENDER3D
    if (accel) { I_Render3DShutdown(); accel = false; }
#endif
    SDL_DestroyTexture(texture); texture = NULL;
    SDL_DestroyRenderer(renderer); renderer = NULL;
    SDL_DestroyWindow(window); window = NULL;
    SDL_QuitSubSystem(SDL_INIT_VIDEO);
}
void I_StartFrame(void)
{
    SlowMotion_Frame();
#ifdef DOOM_RENDER3D
    if (accel) { I_Render3DStartFrame(); I_StartTic(); }
#endif
}
void I_UpdateNoBlit(void) { }

/* Caps Lock's own on/off state (its light), read by G_BuildTiccmd for always run. */
boolean I_CapsLock(void)
{
#ifdef DOOM_TEST_DRIVER
    return false;
#else
    return window && (SDL_GetModState() & SDL_KMOD_CAPS) != 0;
#endif
}

void I_StartTic(void)
{
    if (!window)
        return;
    boolean focused = (SDL_GetWindowFlags(window) & SDL_WINDOW_INPUT_FOCUS) != 0;
    capture_mouse(focused && gamestate == GS_LEVEL && !menuactive && !paused);
    int dx = 0;
#ifdef DOOM_RENDER3D
    /* While the 3D renderer reads the mouse at its steady moment (I_LatchMouse),
       motion read here waits for it; otherwise it goes on at once. */
    boolean hold = accel && captured && latchedAt && SDL_GetTicks() - latchedAt < 100;
    if (!hold && (heldDx || heldDy != 0))
    {
        dx += heldDx;
        if (accel) I_Render3DLook(heldDy);
        heldDx = 0; heldDy = 0;
    }
#endif
    SDL_Event event;
    while (SDL_PollEvent(&event))
    {
        if (event.type == SDL_EVENT_QUIT || event.type == SDL_EVENT_WINDOW_CLOSE_REQUESTED)
            I_Quit();
        if (I_GamepadEvent(&event))
            continue;
        if (event.type == SDL_EVENT_KEY_DOWN || event.type == SDL_EVENT_KEY_UP)
        {
#ifdef DOOM_TEST_DRIVER
            /* Test input comes from D_PostEvent, independent of desktop keys. */
            continue;
#endif
            SDL_Scancode scan = event.key.scancode;
            boolean pressed = event.type == SDL_EVENT_KEY_DOWN;
            if (scan < 0 || scan >= SDL_SCANCODE_COUNT)
                continue;
            if (pressed) I_GamepadOtherInput();
#ifdef DOOM_RENDER3D
            /* The in-game F4 panel takes the keyboard, key repeat included;
               on its Bindings page the next key pressed may be the one to bind. */
            if (accel && I_Render3DSettingsOpen())
            {
                int code = translate(scan, event.key.key);
                if (!pressed) continue;
                if (I_Render3DSettingsCapturing())
                {
                    if (scan == SDL_SCANCODE_ESCAPE) I_Render3DSettingsKey(SDL_SCANCODE_ESCAPE, 0);
                    else if (code && !event.key.repeat) I_Render3DSettingsBind(code);
                }
                else if (code && !event.key.repeat && Bind_Role(code, NULL) == GAME_ACTION_SCREENSHOT)
                    I_Render3DScreenshot();
                else
                    I_Render3DSettingsKey(labelled(scan, event.key.key), (event.key.mod & SDL_KMOD_SHIFT) != 0);
                continue;
            }
#endif
            if (pressed && event.key.repeat)
                continue;
            if (pressed && labelled(scan, event.key.key) == SDL_SCANCODE_Q && (event.key.mod & SDL_KMOD_GUI))
                I_Quit();
#ifdef DOOM_RENDER3D
            if (accel && scan == SDL_SCANCODE_F4)
            {
                if (pressed) I_OpenSettingsPanel();
                continue;
            }
#endif
            /* A release lets go of what the press gave, though the menu
               may have opened or closed in between. */
            int key = !pressed && keys[scan] ? keys[scan] : translate(scan, event.key.key);
            /* The platform's own bound keys (bindings.h) act here; the
               flashlight's, the view's and the sun's also go on, so cheats
               such as "idfly" or "idmus" can be typed. */
            game_action_role role = key ? Bind_Role(key, NULL) : GAME_ACTION_GAME;
            if (role != GAME_ACTION_GAME && !keys[scan])
            {
                int handled = pressed ? I_PlatformAction(role) : 1;
                if (handled && role != GAME_ACTION_FLASHLIGHT && role != GAME_ACTION_CENTER_VIEW && role != GAME_ACTION_GYRO
                    && role != GAME_ACTION_SUN_AIM && role != GAME_ACTION_SUN_BACK)
                    continue;
            }
            if (key)
            {
                keys[scan] = pressed ? key : 0;
                post(pressed ? ev_keydown : ev_keyup, key, 0, 0);
            }
        }
        else if (event.type == SDL_EVENT_WINDOW_FOCUS_LOST)
        {
            release_all();
            capture_mouse(false);
        }
        else if (event.type == SDL_EVENT_MOUSE_MOTION && captured)
        {
#ifdef DOOM_RENDER3D
            if (hold) { heldDx += (int)event.motion.xrel; heldDy += event.motion.yrel; continue; }
#endif
            dx += (int)event.motion.xrel;
#ifdef DOOM_RENDER3D
            if (accel) I_Render3DLook(event.motion.yrel);
#endif
        }
        else
        {
            /* The pointer comes back from hiding under a pad's use. */
            if (event.type == SDL_EVENT_MOUSE_MOTION && !SDL_CursorVisible())
                SDL_ShowCursor();
            int button = event.type == SDL_EVENT_MOUSE_BUTTON_DOWN || event.type == SDL_EVENT_MOUSE_BUTTON_UP
                       ? mouse_button(event.button.button) : -1;
            if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN) I_GamepadOtherInput();
#ifdef DOOM_RENDER3D
            if (accel && I_Render3DSettingsOpen())
            {
                if (event.type == SDL_EVENT_MOUSE_MOTION)
                    I_Render3DSettingsMouse(event.motion.x, event.motion.y, 0);
                else if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                {
                    if (I_Render3DSettingsCapturing()) { if (button >= 0) I_Render3DSettingsBind(KEY_MOUSE1 + button); }
                    else I_Render3DSettingsMouse(event.button.x, event.button.y,
                                                 event.button.button == SDL_BUTTON_RIGHT ? 3 : 1);
                }
                else if (event.type == SDL_EVENT_MOUSE_WHEEL && event.wheel.y != 0)
                {
                    if (I_Render3DSettingsCapturing()) I_Render3DSettingsBind(event.wheel.y > 0 ? KEY_WHEELUP : KEY_WHEELDOWN);
                    else I_Render3DSettingsKey(event.wheel.y > 0 ? SDL_SCANCODE_UP : SDL_SCANCODE_DOWN, 0);
                }
                continue;
            }
#endif
            if (button >= 0)
            {
                /* Buttons 1-5 reach the game as keys (G_Responder); one
                   bound to the platform's own acts here instead. */
                int mask = 1 << button;
                if (event.type == SDL_EVENT_MOUSE_BUTTON_DOWN)
                {
                    if (event.button.button == SDL_BUTTON_RIGHT) SlowMotion_Button();
                    game_action_role role = Bind_Role(KEY_MOUSE1 + button, NULL);
                    if (role != GAME_ACTION_GAME && I_PlatformAction(role) && role != GAME_ACTION_FLASHLIGHT)
                        continue;
                    buttons |= mask;
                }
                else if (buttons & mask) buttons &= ~mask;
                else continue;
                post(ev_mouse, buttons, 0, 0);
            }
            else if (event.type == SDL_EVENT_MOUSE_WHEEL && captured)
            {
                /* A notch is a key pressed and let go at once (the weapon keys). */
                int notches = event.wheel.integer_y;
                if (event.wheel.direction == SDL_MOUSEWHEEL_FLIPPED) notches = -notches;
                for (; notches != 0; notches += notches > 0 ? -1 : 1)
                {
                    int code = notches > 0 ? KEY_WHEELUP : KEY_WHEELDOWN;
                    game_action_role role = Bind_Role(code, NULL);
                    if (role != GAME_ACTION_GAME) I_PlatformAction(role);
                    else { post(ev_keydown, code, 0, 0); post(ev_keyup, code, 0, 0); }
                }
            }
        }
    }
    if (dx)
        post(ev_mouse, buttons, dx * 4, 0);
    /* A pad's look stick turns like the mouse, at the renderer's moment too. */
    int turn, view = !captured ? GAMEPAD_VIEW_OFF : GAMEPAD_VIEW_NOW;
    float look;
#ifdef DOOM_RENDER3D
    if (captured && hold) view = GAMEPAD_VIEW_LATER;
#endif
    I_GamepadFrame(view, &turn, &look);
    if (turn)
        post(ev_mouse, buttons, turn, 0);
#ifdef DOOM_RENDER3D
    if (accel && look != 0) I_Render3DLook(look);
#endif
}

#ifdef DOOM_RENDER3D
/* The 3D renderer reads the mouse when the call that waits for the display
   returns (scene3d/pacing.cpp): each frame then takes one display interval
   of motion, so a steady hand turns and looks steadily. Read anywhere else
   in the frame, the interval stretched and shrank with the work before it.
   Motion I_StartTic met meanwhile was held for this; other events keep
   their order for I_StartTic. */
void I_LatchMouse(void)
{
    if (!window || !accel || !captured)
    {
        latchedAt = 0;
        return;
    }
    latchedAt = SDL_GetTicks();
    if (!latchedAt) latchedAt = 1;
    SDL_PumpEvents();
    SDL_Event events[64];
    int count, dx = heldDx;
    float dy = heldDy;
    heldDx = 0; heldDy = 0;
    while ((count = SDL_PeepEvents(events, 64, SDL_GETEVENT, SDL_EVENT_MOUSE_MOTION, SDL_EVENT_MOUSE_MOTION)) > 0)
        for (int i = 0; i < count; ++i)
        {
            dx += (int)events[i].motion.xrel;
            dy += events[i].motion.yrel;
        }
    if (dy != 0)
        I_Render3DLook(dy);
    if (dx)
        post(ev_mouse, buttons, dx * 4, 0);
    int turn;
    float look;
    I_GamepadFrame(GAMEPAD_VIEW_NOW, &turn, &look);
    if (look != 0)
        I_Render3DLook(look);
    if (turn)
        post(ev_mouse, buttons, turn, 0);
}
#endif

#ifdef DOOM_RENDER3D
/* Damage, pickup and radiation suit flashes are PLAYPAL's base palette blended toward one
   colour. Recoloring every texture through them tinted the whole 3D world (bloom, glow and
   lights with it); the renderer keeps the base palette and lays the colour over the finished
   picture instead. Fitted per channel (data = a*base + b): the amount is 1-a, the colour
   b/(1-a). A palette that is no such blend (Heretic's E2PAL) is used as it is. */
static boolean PaletteFlash(const byte *data, float tint[4])
{
    const byte *base = W_CacheLumpName("PLAYPAL", PU_CACHE);
    float a[3], b[3], amount = 0, error = 0;
    tint[0] = tint[1] = tint[2] = tint[3] = 0;
    if (!memcmp(data, base, 768)) return true;
    for (int c = 0; c < 3; ++c)
    {
        double sx = 0, sy = 0, sxx = 0, sxy = 0;
        for (int i = 0; i < 256; ++i)
        {
            double x = base[3*i+c], y = data[3*i+c];
            sx += x; sy += y; sxx += x*x; sxy += x*y;
        }
        double d = 256*sxx - sx*sx;
        if (d <= 0) return false;
        a[c] = (float)((256*sxy - sx*sy) / d);
        b[c] = (float)((sy - a[c]*sx) / 256);
        for (int i = 0; i < 256; ++i)
        {
            float e = data[3*i+c] - (a[c]*base[3*i+c] + b[c]);
            error += e*e;
        }
        amount += (1 - a[c]) / 3;
    }
    if (error / 768 > 9 || amount <= 0.004f || amount > 1) return false;
    for (int c = 0; c < 3; ++c)
    {
        int level = (int)(b[c] / amount + 0.5f);
        level = level < 0 ? 0 : level > 255 ? 255 : level;
        tint[c] = gammatable[usegamma][level] / 255.0f;
    }
    tint[3] = amount;
    return true;
}
#endif
void I_PickupTint(const byte *color, float amount)
{
#ifdef DOOM_RENDER3D
    /* Colour < 0: the palette flash's own (the WAD's bonus gold), at this amount. */
    float tint[4] = {-1, -1, -1, amount};
    if (!accel) return;
    if (color)
        for (int c = 0; c < 3; ++c) tint[c] = gammatable[usegamma][color[c]] / 255.0f;
    I_Render3DPickupTint(tint);
#else
    (void)color; (void)amount;
#endif
}
void I_SetPalette(byte *data)
{
#ifdef DOOM_RENDER3D
    float tint[4];
    if (accel && PaletteFlash(data, tint))
    {
        I_Render3DScreenTint(tint);
        data = W_CacheLumpName("PLAYPAL", PU_CACHE);
    }
    else if (accel)
    {
        tint[0] = tint[1] = tint[2] = tint[3] = 0;
        I_Render3DScreenTint(tint);
    }
#endif
    for (int i = 0; i < 256; ++i)
        palette[i] = UINT32_C(0xff000000)
                   | (uint32_t)gammatable[usegamma][data[3*i]] << 16
                   | (uint32_t)gammatable[usegamma][data[3*i+1]] << 8
                   | gammatable[usegamma][data[3*i+2]];
}
void I_FinishUpdate(void)
{
#ifdef DOOM_TEST_DRIVER
    extern void I_TestFrame(void);
    I_TestFrame();
#endif
    for (int i = 0; i < SCREENWIDTH * SCREENHEIGHT; ++i)
        pixels[i] = palette[screens[0][i]];
#ifdef DOOM_RENDER3D
    if (accel) { I_Render3DPresent(pixels, palette); I_MusicFrame(); return; }
#endif
    SDL_UpdateTexture(texture, NULL, pixels, SCREENWIDTH * sizeof(uint32_t));
    SDL_SetRenderDrawColor(renderer, 0, 0, 0, 255);
    SDL_RenderClear(renderer);
    SDL_RenderTexture(renderer, texture, NULL, NULL);
    SDL_RenderPresent(renderer);
    I_MusicFrame();
}
void I_ReadScreen(byte *screen)
{
    memcpy(screen, screens[0], SCREENWIDTH * SCREENHEIGHT);
}
