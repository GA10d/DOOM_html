// Sound for the browser build.
// Sound effects: software mixer over the WAD's 8-bit DMX samples.
// Music: MUS sequencer driving a small 2-operator FM synth that reads
// the OPL instrument definitions from the WAD's GENMIDI lump.
// The page pulls audio with snd_mix(); everything runs on one thread.

#include <stdio.h>
#include <string.h>

#include "z_zone.h"
#include "i_system.h"
#include "i_sound.h"
#include "w_wad.h"
#include "doomdef.h"
#include "doomstat.h"
#include "sounds.h"

#define MAXMIX   4096
#define NSFX     16
#define NVOICE   20
#define SFXGAIN  0.45f
#define MUSGAIN  0.16f

static float mixbuf[MAXMIX * 2];
static float rate = 44100;

// 2^x for x <= 0 (attenuation curves, pitch)
static float exp2f_(float x)
{
    int   i;
    float f, p;
    if (x < -30)
        return 0;
    i = (int)x;
    if (i > x)                  // floor for negatives
        i--;
    f = x - i;                  // [0,1)
    p = 1 + f * (0.6931472f + f * (0.2402265f + f * (0.0555041f + f * 0.0096181f)));
    return i >= 0 ? p * (float)(1 << i) : p / (float)(1 << -i);
}

// --------------------------------------------------------- sound effects

typedef struct
{
    const byte *data;
    unsigned    pos, end;       // 16.16
    float       srate;          // sample rate * pitch factor
    float       l, r;
    int         handle, rate;
} sfxch_t;

static sfxch_t sfxch[NSFX];
static int     nexthandle = 1;

void I_InitSound(void) {}
void I_UpdateSound(void) {}
void I_SubmitSound(void) {}
void I_ShutdownSound(void) {}
void I_SetChannels(void) {}

int I_GetSfxLumpNum(sfxinfo_t *sfx)
{
    char name[16];
    if (sfx->link)
        sfx = sfx->link;
    sprintf(name, "ds%s", sfx->name);
    return W_CheckNumForName(name);
}

static void sfx_params(sfxch_t *c, int vol, int sep, int pitch, int srate)
{
    float v = vol / 15.0f, s = sep + 1, t = s - 257;
    if (v > 1)
        v = 1;
    c->l = v * (1 - s * s / 65536);
    c->r = v * (1 - t * t / 65536);
    c->srate = srate * exp2f_((pitch - 128) / 64.0f);
}

static sfxch_t *sfx_find(int handle)
{
    int i;
    for (i = 0; i < NSFX; i++)
        if (sfxch[i].data && sfxch[i].handle == handle)
            return &sfxch[i];
    return 0;
}

int I_StartSound(int id, int vol, int sep, int pitch, int priority)
{
    int      i, lump = S_sfx[id].lumpnum, len, n;
    byte    *d;
    sfxch_t *c = 0;

    if (lump < 0)
        return -1;
    d = W_CacheLumpNum(lump, PU_STATIC);
    len = W_LumpLength(lump);
    if (len < 8 || d[0] != 3)
        return -1;
    n = d[4] | d[5] << 8 | d[6] << 16 | d[7] << 24;
    if (n > len - 8)
        n = len - 8;

    for (i = 0; i < NSFX; i++)          // free channel, else the oldest
    {
        if (!sfxch[i].data)
        {
            c = &sfxch[i];
            break;
        }
        if (!c || sfxch[i].handle < c->handle)
            c = &sfxch[i];
    }
    c->rate = d[2] | d[3] << 8;
    d += 8;
    if (n > 32)                 // DMX pads 16 samples at both ends
        d += 16, n -= 32;
    c->data = d;
    c->pos = 0;
    c->end = (unsigned)n << 16;
    c->handle = nexthandle++;
    sfx_params(c, vol, sep, pitch, c->rate);
    return c->handle;
}

void I_StopSound(int handle)
{
    sfxch_t *c = sfx_find(handle);
    if (c)
        c->data = 0;
}

int I_SoundIsPlaying(int handle) { return sfx_find(handle) != 0; }

void I_UpdateSoundParams(int handle, int vol, int sep, int pitch)
{
    sfxch_t *c = sfx_find(handle);
    if (c)
        sfx_params(c, vol, sep, pitch, c->rate);
}

// ------------------------------------------------------------- FM synth

typedef struct              // GENMIDI operator, register order
{
    byte tvskm, attack, sustain, wave, ksl, level;
} genop_t;

typedef struct
{
    genop_t mod;
    byte    feedback;
    genop_t car;
    byte    unused;
    short   offset;
} genvoice_t;

typedef struct
{
    unsigned short flags;
    byte           finetune, fixednote;
    genvoice_t     v[2];
} geninstr_t;

typedef struct
{
    float phase, inc, env, tl;
    float ar, dr, rr, sl;
    float o1, o2;
    int   stage, wave, sustain, mult;
} op_t;

typedef struct
{
    op_t   m, c;
    int    chan, note, on, age, add;
    float  fb, amp, pitch;      // pitch: midi note incl. offset/detune
} voice_t;

static float       sintab[1024];
static geninstr_t *genmidi;
static voice_t     voices[NVOICE];
static int         voiceage;
static const float multab[16] = {0.5f,1,2,3,4,5,6,7,8,9,10,10,12,12,15,15};

static float wavesample(int w, int i)
{
    float s = sintab[i & 1023];
    switch (w & 3)
    {
      case 1: return s > 0 ? s : 0;
      case 2: return s > 0 ? s : -s;
      case 3: return i & 256 ? 0 : s > 0 ? s : -s;
    }
    return s;
}

static float op_out(op_t *o, float pm)
{
    float a = exp2f_(-(o->env + o->tl) * 0.1660964f);
    int   i = (int)((o->phase + pm) * 1024 + 4096 * 1024);
    o->phase += o->inc;
    if (o->phase >= 1)
        o->phase -= 1;
    return wavesample(o->wave, i) * a;
}

static void op_env(op_t *o)
{
    switch (o->stage)
    {
      case 0:
        o->env -= (o->env + 1) * o->ar;
        if (o->env <= 0.05f)
            o->env = 0, o->stage = 1;
        break;
      case 1:
        o->env += o->dr;
        if (o->env >= o->sl)
            o->env = o->sl, o->stage = 2;
        break;
      case 2:
        if (!o->sustain)
            o->env += o->rr;
        break;
      default:
        o->env += o->rr;
    }
    if (o->env > 96)
        o->env = 96;
}

// time (s) of a full 96dB decay at rate 1, halving per step
static float decay_rate(int r)
{
    return r ? 96 / (39.28064f * rate) * (float)(1 << (r - 1)) : 0;
}

static void op_set(op_t *o, const genop_t *g)
{
    int a = g->attack >> 4;
    o->mult = g->tvskm & 15;
    o->sustain = g->tvskm & 0x20;
    o->wave = g->wave;
    o->tl = (g->level & 63) * 0.75f;
    o->ar = a == 15 ? 1 : a ? 4.48f * (float)(1 << (a - 1)) / (2.82624f * rate) : 0;
    o->dr = decay_rate(g->attack & 15);
    o->sl = (g->sustain >> 4) * 3.0f;
    o->rr = decay_rate(g->sustain & 15);
    o->stage = 0;
    o->env = 96;
    o->phase = o->o1 = o->o2 = 0;
}

static void voice_freq(voice_t *v, float bend)
{
    float f = 440 * exp2f_((v->pitch + bend - 69 - 120) / 12.0f) * 1024;
    v->m.inc = f * multab[v->m.mult] / rate;
    v->c.inc = f * multab[v->c.mult] / rate;
}

static float synth_voice(voice_t *v)
{
    float fbm = (v->m.o1 + v->m.o2) * v->fb;
    float m = op_out(&v->m, fbm), out;
    v->m.o2 = v->m.o1;
    v->m.o1 = m;
    out = v->add ? m + op_out(&v->c, 0) : op_out(&v->c, m * 4);
    op_env(&v->m);
    op_env(&v->c);
    if (v->c.env >= 96 && (!v->add || v->m.env >= 96))
        v->on = -1;             // silent: free
    return out * v->amp;
}

// -------------------------------------------------------- MUS sequencer

static const byte *mus, *mus_p, *mus_start, *mus_end;
static int   mus_playing, mus_paused, mus_loop;
static float mus_delay, mus_vol = 0.5f;
static byte  ch_instr[16], ch_vol[16], ch_pan[16], ch_last[16], ch_bend[16];

static void ch_reset(int c)
{
    ch_vol[c] = 100;
    ch_pan[c] = 64;
    ch_bend[c] = 128;
    ch_last[c] = 127;
}

static void notes_off(int chan)     // chan < 0: all
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (voices[i].on > 0 && (chan < 0 || voices[i].chan == chan))
        {
            voices[i].on = 0;
            voices[i].m.stage = voices[i].c.stage = 3;
        }
}

static float ch_amp(int chan, int vel)
{
    return MUSGAIN * mus_vol * vel * ch_vol[chan] / (127.0f * 127.0f);
}

static void note_on(int chan, int note, int vel)
{
    int         i, k, n, instr = ch_instr[chan];
    geninstr_t *ins;

    if (chan == 15)
    {
        if (note < 35 || note > 81)
            return;
        instr = 128 + note - 35;
    }
    ins = &genmidi[instr];
    for (k = 0; k < 1 + ((ins->flags & 4) != 0); k++)
    {
        const genvoice_t *g = &ins->v[k];
        voice_t *v = 0;
        for (i = 0; i < NVOICE; i++)        // free, else oldest released,
        {                                   // else oldest
            voice_t *w = &voices[i];
            int ws = w->on < 0 ? 0 : w->on == 0 ? 1 : 2;
            int vs = !v ? 3 : v->on < 0 ? 0 : v->on == 0 ? 1 : 2;
            if (ws < vs || (ws == vs && w->age < v->age))
                v = w;
        }
        op_set(&v->m, &g->mod);
        op_set(&v->c, &g->car);
        v->add = g->feedback & 1;
        n = (g->feedback >> 1) & 7;
        v->fb = n ? exp2f_(n - 7) : 0;
        v->chan = chan;
        v->note = note;
        v->on = 1;
        v->age = ++voiceage;
        v->amp = ch_amp(chan, vel);
        v->pitch = ((ins->flags & 1) ? ins->fixednote : note) + g->offset
                 + (k ? ((ins->finetune >> 1) - 64) / 32.0f : 0);
        voice_freq(v, (ch_bend[chan] - 128) / 64.0f);
    }
}

static void note_off(int chan, int note)
{
    int i;
    for (i = 0; i < NVOICE; i++)
        if (voices[i].on > 0 && voices[i].chan == chan && voices[i].note == note)
        {
            voices[i].on = 0;
            voices[i].m.stage = voices[i].c.stage = 3;
        }
}

static void mus_event(void)
{
    int  i, ev, chan, a, b, t;
    float spt = rate / 140;

    if (mus_p >= mus_end)
        ev = 0x60;
    else
        ev = *mus_p++;
    chan = ev & 15;
    switch ((ev >> 4) & 7)
    {
      case 0:
        note_off(chan, *mus_p++ & 127);
        break;
      case 1:
        a = *mus_p++;
        if (a & 128)
            ch_last[chan] = *mus_p++ & 127;
        note_on(chan, a & 127, ch_last[chan]);
        break;
      case 2:
        ch_bend[chan] = *mus_p++;
        for (i = 0; i < NVOICE; i++)
            if (voices[i].on >= 0 && voices[i].chan == chan)
                voice_freq(&voices[i], (ch_bend[chan] - 128) / 64.0f);
        break;
      case 3:
        a = *mus_p++;
        if (a == 10 || a == 11)
            notes_off(chan);
        else if (a == 14)
            ch_reset(chan);
        break;
      case 4:
        a = *mus_p++;
        b = *mus_p++ & 127;
        if (a == 0)
            ch_instr[chan] = b;
        else if (a == 3 || a == 4)
        {
            (a == 3 ? ch_vol : ch_pan)[chan] = b;
            for (i = 0; i < NVOICE; i++)
                if (a == 3 && voices[i].on >= 0 && voices[i].chan == chan)
                    voices[i].amp = ch_amp(chan, ch_last[chan]);
        }
        break;
      case 6:
        notes_off(-1);
        if (!mus_loop)
        {
            mus_playing = 0;
            return;
        }
        mus_p = mus_start;
        mus_delay += spt;       // never spin on an empty score
        return;
    }
    if (ev & 128)
    {
        t = 0;
        do
        {
            a = mus_p < mus_end ? *mus_p++ : 0;
            t = t * 128 + (a & 127);
        } while (a & 128);
        mus_delay += t * spt;
    }
}

static void music_render(float *l, float *r, int n)
{
    int   i, k;
    while (n > 0)
    {
        int chunk = n;
        if (mus_playing && !mus_paused)
        {
            while (mus_delay < 1 && mus_playing)
                mus_event();
            if (mus_delay < chunk)
                chunk = (int)mus_delay;
            if (chunk < 1)
                chunk = 1;
            mus_delay -= chunk;
        }
        for (k = 0; k < NVOICE; k++)
        {
            voice_t *v = &voices[k];
            float pl, pr;
            if (v->on < 0)
                continue;
            pr = ch_pan[v->chan] / 64.0f;
            pl = 2 - pr;
            if (pl > 1) pl = 1;
            if (pr > 1) pr = 1;
            for (i = 0; i < chunk && v->on >= 0; i++)
            {
                float s = synth_voice(v);
                l[i] += s * pl;
                r[i] += s * pr;
            }
        }
        l += chunk;
        r += chunk;
        n -= chunk;
    }
}

void I_InitMusic(void) {}
void I_ShutdownMusic(void) {}

void I_SetMusicVolume(int volume)
{
    mus_vol = volume > 15 ? 1 : volume / 15.0f;
}

void I_PauseSong(int handle)
{
    mus_paused = 1;
    notes_off(-1);
}

void I_ResumeSong(int handle) { mus_paused = 0; }

int I_RegisterSong(void *data)
{
    const byte *d = data;
    int i, lump;

    if (!sintab[256])
    {
        for (i = 0; i < NVOICE; i++)
            voices[i].on = -1;
        for (i = 0; i < 1024; i++)
        {
            float x = (i < 512 ? i : i - 512) * (3.14159265f / 512) - 1.5707963f, x2 = x * x;
            float c = 1 - x2 / 2 * (1 - x2 / 12 * (1 - x2 / 30 * (1 - x2 / 56)));   // cos(x)
            sintab[i] = i < 512 ? c : -c;
        }
    }
    if (!genmidi && (lump = W_CheckNumForName("GENMIDI")) >= 0)
        genmidi = (geninstr_t *)((byte *)W_CacheLumpNum(lump, PU_STATIC) + 8);
    if (!genmidi || memcmp(d, "MUS\x1a", 4))
        return 0;
    mus = d;
    mus_start = d + (d[6] | d[7] << 8);
    mus_end = mus_start + (d[4] | d[5] << 8);
    return 1;
}

void I_PlaySong(int handle, int looping)
{
    int i;
    if (!handle)
        return;
    notes_off(-1);
    for (i = 0; i < 16; i++)
    {
        ch_reset(i);
        ch_instr[i] = 0;
    }
    mus_p = mus_start;
    mus_loop = looping;
    mus_delay = 0;
    mus_paused = 0;
    mus_playing = 1;
}

void I_StopSong(int handle)
{
    mus_playing = 0;
    notes_off(-1);
}

void I_UnRegisterSong(int handle)
{
    mus_playing = 0;
    mus = 0;
}

// ---------------------------------------------------------------- output

// Mix n stereo frames at the given output rate. Returns planar floats:
// n left samples followed by n right samples.
WASM_EXPORT(snd_mix) float *snd_mix(int n, int outrate)
{
    float *l = mixbuf, *r;
    int    i, k;

    if (n > MAXMIX)
        n = MAXMIX;
    r = mixbuf + n;
    if (outrate != (int)rate)
        rate = outrate, notes_off(-1);
    memset(mixbuf, 0, sizeof(float) * 2 * n);

    for (k = 0; k < NSFX; k++)
    {
        sfxch_t *c = &sfxch[k];
        unsigned step;
        if (!c->data)
            continue;
        step = (unsigned)(c->srate * 65536 / rate);
        for (i = 0; i < n; i++)
        {
            float s = (c->data[c->pos >> 16] - 128) * (SFXGAIN / 128);
            l[i] += s * c->l;
            r[i] += s * c->r;
            c->pos += step;
            if (c->pos >= c->end)
            {
                c->data = 0;
                break;
            }
        }
    }
    if (genmidi)
        music_render(l, r, n);
    for (i = 0; i < 2 * n; i++)
        if (mixbuf[i] > 1) mixbuf[i] = 1;
        else if (mixbuf[i] < -1) mixbuf[i] = -1;
    return mixbuf;
}
