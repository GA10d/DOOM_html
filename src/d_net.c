// Single player replacement for the networked tic scheduler.
// Builds one ticcmd per elapsed tic and runs whatever is ready,
// never waiting: the page calls us once per animation frame.

#include "m_menu.h"
#include "i_system.h"
#include "g_game.h"
#include "doomdef.h"
#include "doomstat.h"

ticcmd_t    netcmds[MAXPLAYERS][BACKUPTICS];
int         nettics[MAXNETNODES];
int         maketic;
int         ticdup = 1;
doomcom_t  *doomcom;
doomdata_t *netbuffer;

static doomcom_t localcom;
static int       lasttime = -1;

void D_ProcessEvents(void);
void G_BuildTiccmd(ticcmd_t *cmd);
void D_DoAdvanceDemo(void);
extern boolean advancedemo;

void NetUpdate(void)
{
    int nowtime = I_GetTime();
    int newtics = lasttime < 0 ? 1 : nowtime - lasttime;

    lasttime = nowtime;
    while (newtics-- > 0)
    {
        I_StartTic();
        D_ProcessEvents();
        if (maketic - gametic >= BACKUPTICS / 2 - 1)
            break;              // running slow: drop time rather than jump
        G_BuildTiccmd(&netcmds[consoleplayer][maketic % BACKUPTICS]);
        maketic++;
    }
}

void D_CheckNetGame(void)
{
    doomcom = &localcom;
    netbuffer = &doomcom->data;
    doomcom->id = DOOMCOM_ID;
    doomcom->numplayers = doomcom->numnodes = 1;
    doomcom->ticdup = 1;
    netgame = false;
    consoleplayer = displayplayer = 0;
    playeringame[0] = true;
}

void D_QuitNetGame(void) {}

// Returns the number of tics that ran.
int TryRunTics(void)
{
    int counts;

    NetUpdate();
    counts = maketic - gametic;
    if (counts <= 0)
        return 0;
    while (counts--)
    {
        if (advancedemo)
            D_DoAdvanceDemo();
        M_Ticker();
        G_Ticker();
        gametic++;
    }
    return 1;
}
