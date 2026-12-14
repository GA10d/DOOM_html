// Browser platform layer: system, video, input and entry points.
// The page drives the game: doom_start() once, then doom_frame() per
// animation frame. Keys and mouse arrive through doom_key()/doom_mouse().

#include <stdlib.h>
#include <stdio.h>
#include <string.h>

#include "doomdef.h"
#include "doomstat.h"
#include "d_main.h"
#include "d_event.h"
#include "g_game.h"
#include "m_argv.h"
#include "m_misc.h"
#include "v_video.h"
#include "i_system.h"
#include "i_video.h"
#include "i_sound.h"

WASM_IMPORT(js_time) double js_time(void);
WASM_IMPORT(js_draw) void js_draw(const unsigned *rgba);

// ------------------------------------------------------------ system

#define ZONE_MB 32

ticcmd_t emptycmd;
ticcmd_t *I_BaseTiccmd(void) { return &emptycmd; }
void I_Tactile(int on, int off, int total) {}

byte *I_ZoneBase(int *size)
{
    *size = ZONE_MB << 20;
    return malloc(*size);
}

byte *I_AllocLow(int length) { return calloc(length, 1); }

int I_GetTime(void)
{
    static double base = -1;
    double t = js_time();
    if (base < 0)
        base = t;
    return (int)((t - base) * (TICRATE / 1000.0));
}

void I_Init(void) { I_InitSound(); }
void I_WaitVBL(int count) {}
void I_BeginRead(void) {}
void I_EndRead(void) {}

void I_Quit(void)
{
    M_SaveDefaults();
    exit(0);
}

void I_Error(char *error, ...)
{
    static int inerror;
    char buf[256];
    va_list ap;

    va_start(ap, error);
    vsnprintf(buf, sizeof buf, error, ap);
    va_end(ap);
    printf("Error: %s\n", buf);
    if (demorecording && !inerror++)
        G_CheckDemoStatus();
    exit(1);
}

// ------------------------------------------------------------- video

static unsigned palette[256];
static unsigned rgba[SCREENWIDTH * SCREENHEIGHT];

void I_InitGraphics(void) {}
void I_ShutdownGraphics(void) {}
void I_StartFrame(void) {}
void I_UpdateNoBlit(void) {}

void I_SetPalette(byte *p)
{
    int i;
    byte *g = gammatable[usegamma];
    for (i = 0; i < 256; i++, p += 3)
        palette[i] = 0xff000000u | g[p[2]] << 16 | g[p[1]] << 8 | g[p[0]];
}

void I_FinishUpdate(void)
{
    int i;
    byte *s = screens[0];
    for (i = 0; i < SCREENWIDTH * SCREENHEIGHT; i++)
        rgba[i] = palette[s[i]];
    js_draw(rgba);
}

void I_ReadScreen(byte *scr)
{
    memcpy(scr, screens[0], SCREENWIDTH * SCREENHEIGHT);
}

// ------------------------------------------------------------- input

static int mouse_dx, mouse_b, mouse_ob;

WASM_EXPORT(doom_key) void doom_key(int down, int key)
{
    event_t ev;
    ev.type = down ? ev_keydown : ev_keyup;
    ev.data1 = key;
    ev.data2 = ev.data3 = 0;
    D_PostEvent(&ev);
}

WASM_EXPORT(doom_mouse) void doom_mouse(int dx, int buttons)
{
    mouse_dx += dx;
    mouse_b = buttons;
}

void I_StartTic(void)
{
    event_t ev;
    if (!mouse_dx && mouse_b == mouse_ob)
        return;
    ev.type = ev_mouse;
    ev.data1 = mouse_b;
    ev.data2 = mouse_dx;
    ev.data3 = 0;
    D_PostEvent(&ev);
    mouse_dx = 0;
    mouse_ob = mouse_b;
}

// ------------------------------------------------------- entry points

WASM_EXPORT(doom_alloc) void *doom_alloc(int n) { return malloc(n); }

void D_RunFrame(void);

// args: space separated command line, e.g. "-warp 1 2 -skill 4"
WASM_EXPORT(doom_start) void doom_start(char *args)
{
    static char *argv[32];
    int argc = 0;

    argv[argc++] = "doom";
    while (*args && argc < 31) {
        while (*args == ' ')
            *args++ = 0;
        if (*args)
            argv[argc++] = args;
        while (*args && *args != ' ')
            args++;
    }
    argv[argc] = 0;
    myargc = argc;
    myargv = argv;
    D_DoomMain();
}

WASM_EXPORT(doom_frame) void doom_frame(void) { D_RunFrame(); }

// the page calls this when hidden, so settings survive closing the tab
WASM_EXPORT(doom_savecfg) void doom_savecfg(void) { M_SaveDefaults(); }
