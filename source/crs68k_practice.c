/*
 * Cho Ren Sha 68k (Windows ver1.10, build 2025/06/15 WIP19) practice tool.
 *
 * Built as a dinput8.dll proxy: drop it next to cho_ren_sha_68k.exe.
 * It forwards DirectInput to the real system dinput8.dll and hooks the game's
 * per-frame logic call and its input poll, so it can:
 *   - move with W/A/S/D as well as the arrow keys
 *   - fire without holding the Shot button (auto-fire)
 *   - turn the title's START and CONTINUE into START NEW RUN and PRACTICE
 *   - confirm with Enter in the menus
 * and in practice runs only:
 *   - save / load a state (in memory, this session only)
 *   - start a run at any stage and section of either loop, with a chosen loadout
 *   - reload that state when you're hit (can be switched off)
 *   - toggle invincibility (the game's own leftover MUTEKI flag)
 *   - run the game slower or faster (by setting its own frame timer)
 * START NEW RUN is the stock game from stage 1; only the first two apply to it.
 * PRACTICE opens a menu with all the settings, and practice runs start from there.
 *
 * Every address below was taken from that exact build. The DLL checks the exe's
 * timestamp, size and the bytes it touches; on any mismatch it does nothing but
 * forward DirectInput.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdint.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------------------- */
/* Build identity                                                             */
/* ------------------------------------------------------------------------- */
#define EXPECT_TIMESTAMP 0x684e6097u
#define EXPECT_IMAGESIZE 0x842000u

#define RVA_INSTANCE     0x1f0440u   /* the game's single big state struct          */
#define RVA_CALLSITE     0x0b122u    /* call FUN_14000a070 inside the frame function */
#define RVA_LOGIC        0x0a070u    /* game logic / scene dispatcher                */
#define RVA_POLLSITE     0x0ab14u    /* call FUN_140050620 at the top of the frame function */
#define RVA_POLL         0x50620u    /* read keyboard + controller into the button block    */
#define RVA_CONT_SE      0x05386u    /* mov edx,0x104: the sound of the title's CONTINUE     */
#define RVA_SETPOWER     0x0d540u    /* apply shot power level (inst, level)        */
#define RVA_HUD_STOCK    0x0d690u    /* redraw lives / bombs HUD                     */
#define RVA_HUD_SCORE    0x0b2a0u    /* redraw SC / HI HUD                           */
#define RVA_BG_TILE      0x53640u    /* draw one 32x32 BG tile                       */
#define RVA_BG_FULL      0x53980u    /* full BG redraw from scroll state             */
#define RVA_TEXT         0x50dc0u    /* text plane print (inst, col, row, str)       */
#define RVA_PLAY_BGM     0x4db00u    /* play BGM (audio, n)                          */
#define RVA_STOP_BGM     0x4dc00u    /* stop BGM (audio)                             */
#define RVA_PLAY_SE      0x4dc70u    /* play sound effect (audio, n)                 */
#define RVA_LOAD_DEMO    0x5d090u    /* reload etc_dat/demo.rep into the replay streams */
#define RVA_FPS          0x1f0420u   /* double: frame rate of the game's own frame timer (60.0) */
#define RVA_SYNC_SITE    0x020ceu    /* cmovne edx,esi in the main loop: wait for vsync instead of that timer */
#define RVA_STR_PAUSE    0x1d1cd8u   /* "pause"                                      */
#define RVA_STR_FPSOFF   0x1d1f28u
#define RVA_STR_FPSON    0x1d1f00u

typedef struct { uint32_t rva; uint8_t bytes[8]; } Sig;
static const Sig kSigs[] = {
    { RVA_LOGIC,     {0x40,0x53,0x57,0x41,0x54,0x41,0x55,0x41} },
    { RVA_POLL,      {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x81} },
    { RVA_CONT_SE,   {0xba,0x04,0x01,0x00,0x00,0xc7,0x83,0xb8} },
    { RVA_SETPOWER,  {0x44,0x0f,0xb7,0x81,0x48,0xb6,0x31,0x00} },
    { RVA_HUD_STOCK, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74} },
    { RVA_HUD_SCORE, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c} },
    { RVA_BG_TILE,   {0x48,0x89,0x5c,0x24,0x10,0x44,0x89,0x44} },
    { RVA_BG_FULL,   {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c} },
    { RVA_TEXT,      {0x40,0x53,0x41,0x0f,0xb6,0x01,0x48,0x8b} },
    { RVA_PLAY_BGM,  {0x40,0x53,0x56,0x57,0x48,0x83,0xec,0x30} },
    { RVA_STOP_BGM,  {0x40,0x57,0x48,0x83,0xec,0x20,0x48,0x8b} },
    { RVA_STR_PAUSE, {'p','a','u','s','e',0,0,0} },
    { RVA_LOAD_DEMO, {0x48,0x89,0x54,0x24,0x10,0x55,0x41,0x56} },
    { RVA_PLAY_SE,   {0x40,0x53,0x57,0x41,0x56,0x48,0x83,0xec} },
};

/* ------------------------------------------------------------------------- */
/* Instance field offsets                                                     */
/* ------------------------------------------------------------------------- */
#define O_TEXT_CLEAR   0x201cc8u  /* u8: clear text plane at next submit         */
#define O_BG0_ENABLE   0x3024d0u  /* u8 */
#define O_BG1_ENABLE   0x3028a8u  /* u8 */
#define O_BG0_DISP_Y   0x302104u  /* i32, derived */
#define O_BG1_DISP_Y   0x3024dcu  /* i32, derived */
#define O_BG_XBASE     0x30f3dau  /* i16 */
#define O_BG_POSY      0x30f3e4u  /* i32[2] */
#define O_BG_ROWPTR    0x30f3fcu  /* i16[2] */
#define O_BG_ROWCNT    0x30f400u  /* i16[2] */
#define O_BG_LOOPSTART 0x30f404u  /* i16[2] */
#define O_BG_CACHE     0x30f430u  /* u8[2][0x100] */
#define O_AUDIO        0x31b720u
#define O_FADE_SPEED   0x31ba40u  /* float */
#define O_FADE_CUR     0x31ba44u  /* float */
#define O_FADE_TARGET  0x31ba48u  /* float */
#define O_BGM          0x31ba54u  /* u32, last BGM requested */
#define O_STREAMS      0x31cf28u  /* 11 x 0x18 replay streams */
#define O_BUTTONS      0x31ba70u  /* i32[8]: logical buttons this frame: up, down, left, right, shot, bomb, start, select;
                                   * followed by i32[256]: every key, by DirectInput code */
#define O_BTN_SHOT     0x31ba80u  /* i32: logical Shot button this frame (what the game logic and replay recorder read) */
#define O_SPRITES      0x101c94u  /* u32: sprites in this frame's list */
#define O_TEXT_COUNT   0x301cf4u  /* u32: text cells queued for this frame */
#define O_IN_UP        0x31be90u  /* i32: frames held (game input, any device) */
#define O_IN_DOWN      0x31be94u  /* i32 */
#define O_IN_LEFT      0x31be98u  /* i32 */
#define O_IN_RIGHT     0x31be9cu  /* i32 */
#define O_IN_SHOT      0x31bea0u  /* i32 */
#define O_IN_BOMB      0x31bea4u  /* i32 */
#define O_IN_START     0x31bea8u  /* i32 */
#define O_IN_SELECT    0x31beacu  /* i32 */
#define DIK_ENTER 0x1c
#define DIK_NUMENTER 0x9c
#define DIK_LALT 0x38
#define DIK_RALT 0xb8
#define O_MODE         0x44c2b8u  /* i32 */
#define O_TITLE_IDLE   0x44c2c4u  /* i32: title idle frames (demo starts at 0x181) */
#define O_SCENE        0x44c2bcu  /* i32 */
#define O_SCENE_TIMER  0x44c2c0u  /* i32 */
#define O_STAGE        0x44c870u  /* i32: low nibble stage, 0x10 loop 2, 0x20 impossible */
#define O_RAPID        0x44c87cu  /* i32: this run's AUTO RAPID FIRE: 1 off, 2 on (the game's own setting) */
#define O_CONT_STAGE   0x44c878u  /* i32: where CONTINUE starts */
#define O_TITLE_ITEM   0x44c954u  /* i32: title cursor, 0 = START, 1 = CONTINUE, ... */
#define O_PAUSED       0x44c8b4u  /* i32 */
#define O_STAGE_STATE  0x44c8c6u  /* i16 */
#define O_STAGE_TIMER  0x44c8c8u  /* i16 */
#define O_FPS_MON      0x44c918u  /* i32: 1 off, 2 on */
#define O_MUTEKI       0x44c92cu  /* i32: leftover debug invincibility */
#define O_REPLAY_PAUSE 0x46bbd4u  /* i32: 1 = the PAUSE REPLAY menu is open */
#define O_BOSS_ONLY    0x44c930u  /* i32: leftover debug "skip to boss" */
#define O_LIVES        0x45f424u  /* i16 */
#define O_POWER        0x45f432u  /* i16 0..4 */
#define O_BOMBS        0x45f444u  /* i16 0..5 */
#define O_SHIELD       0x45f44eu  /* i16 0..1 */
#define O_DEAD         0x45f428u  /* i16: death sequence counter, 0 = alive */

#define SCENE_START    8
#define SCENE_INGAME   9
#define SCENE_GAMEOVER 10
#define SCENE_NAME     13
#define SCENE_TO_TITLE 15
#define SCENE_MENU     2
#define MODE_DEMO      5
#define MODE_REPLAY    6

/* Instance regions that make up a save state. Everything else (render thread
 * queues, BG/text surfaces, audio mixer, input, replay list, hi-score table,
 * config, name entry) is left alone. */
typedef struct { uint32_t off, len; } Range;
static const Range kRanges[] = {
    { 0x001c94u, 0x101c98u - 0x001c94u },  /* sprite list (kept on screen while paused) */
    { 0x3073d8u, 0x31b720u - 0x3073d8u },  /* BG map, scroll, palettes, display state   */
    { 0x31d030u, 0x31dc50u - 0x31d030u },  /* replay header, RNG tables + indices        */
    { 0x44c2b8u, 0x44c2ccu - 0x44c2b8u },  /* mode / scene / timers                      */
    { 0x44c860u, 0x44c8ccu - 0x44c860u },  /* score, stage, stage script state           */
    { 0x44cdd8u, 0x46bbc4u - 0x44cdd8u },  /* objects, player, bullets, enemy tables     */
};
#define N_RANGES (sizeof(kRanges)/sizeof(kRanges[0]))
#define N_STREAMS 11

typedef struct {
    int      valid;
    uint8_t *blob;
    size_t   blobSize;
    uint8_t  bg0en, bg1en;
    uint32_t streamCounters[N_STREAMS][2];
    uint32_t bgm;
    float    fadeSpeed, fadeCur, fadeTarget;
} State;

/* ------------------------------------------------------------------------- */
/* Game function types                                                        */
/* ------------------------------------------------------------------------- */
typedef int64_t (*FnLogic)(uint8_t *);
typedef int64_t (*FnPoll)(int32_t *);
typedef void    (*FnInstInt)(uint8_t *, int);
typedef void    (*FnInst)(uint8_t *);
typedef void    (*FnBgTile)(uint8_t *, int, int, int, int);
typedef int64_t (*FnText)(uint8_t *, int, int, const char *);
typedef int64_t (*FnPlayBgm)(uint8_t *, unsigned);
typedef int64_t (*FnStopBgm)(uint8_t *);
typedef int64_t (*FnLoadDemo)(uint8_t *, uint64_t);
typedef int64_t (*FnPlaySe)(uint8_t *, unsigned);

static uint8_t  *g_base;
static uint8_t  *g_inst;
static FnLogic   fnLogic;
static FnPoll    fnPoll;
static FnInstInt fnSetPower;
static FnInst    fnHudStock, fnHudScore, fnBgFull;
static FnBgTile  fnBgTile;
static FnText    fnText;
static FnPlayBgm fnPlayBgm;
static FnStopBgm fnStopBgm;
static FnLoadDemo fnLoadDemo;
static FnPlaySe fnPlaySe;

static int  g_hookInstalled;
static char g_installError[256];
static char g_dir[MAX_PATH];

/* ------------------------------------------------------------------------- */
/* Config                                                                     */
/* ------------------------------------------------------------------------- */
typedef struct {
    int loop, bossBg, power, lockPower, bombs, shield, lives, muteki, autoSave;
    int reload, reloadMode, reloadDelay, autoFire;  /* reload on hit: 0 off, 1 any hit (shield too), 2 deaths only;
                                                     * reloadMode = the last one that wasn't off */
    int speed;                                /* percent */
    int kSave, kLoad, kPrev, kNext, kMuteki, kLock, kReload, kFire, kSlower, kFaster, kNormal;
    int wasd;
    int padEnabled; WORD padSave, padLoad, padPrev, padNext, padReload, padSlower, padFaster;
    int log, record;
} Config;
static Config cfg;
#define SPEED_MIN 20
#define SPEED_MAX 200
static char g_ini[MAX_PATH + 32];

/* ------------------------------------------------------------------------- */
/* Start points                                                               */
/* ------------------------------------------------------------------------- */
/* Stage index is the game's (1-6, 7 = the final stage it labels "STAGE 0").
 * Midbosses per the game's own enemy list (status.cnf): stage 1 RECCA ($202),
 * stage 5 ($213), final stage ($21C). The loop region is only a fallback for
 * when there's no recorded section (see sections.h). */
typedef struct { int16_t state; uint32_t loopStart, loopEnd; } Midboss;
static const Midboss kMid[8] = {
    [1] = { 0x118, 0xffd0ffd0u, 0xffe0ffe0u },
    [5] = { 0x160, 0xfdb0fdb0u, 0xfdc0fdc0u },
    [7] = { 0x160, 0xfcd0fcd0u, 0xfce0fce0u },
};
static int stageLabel(int st) { return st == 7 ? 0 : st; }

/* Recorded section starts: for every stage-script section, the background scroll state
 * and tile cache [0x30f3dc, 0x30f630) plus the script timer at the moment it began. */
#include "sections.h"
#define SEC_BG_START 0x30f3dcu
#define SEC_BG_LEN   (0x30f630u - 0x30f3dcu)

enum { PT_START, PT_PART, PT_MIDBOSS, PT_BOSS, PT_TRUE };   /* PT_TRUE: the true final boss, loop 2 only */
typedef struct { uint8_t stage, kind, part; int16_t sec; uint16_t frame; } Point;
static Point g_pts[160];
static int g_nPts, g_sel;

static void addPoint(int st, int kind, int part, int sec, int frame)
{
    if (g_nPts >= (int)(sizeof g_pts / sizeof g_pts[0])) return;
    Point *p = &g_pts[g_nPts++];
    p->stage = (uint8_t)st; p->kind = (uint8_t)kind; p->part = (uint8_t)part;
    p->sec = (int16_t)sec; p->frame = (uint16_t)frame;
}
static void buildPoints(void)
{
    g_nPts = 0;
    for (int st = 1; st <= 7; st++) {
        addPoint(st, PT_START, 1, -1, 0);
        int part = 1, haveBoss = 0, haveMid = 0;
        for (int i = 0; i < N_SEC; i++) {
            if (kSec[i].stage != st) continue;
            if (kSec[i].state >= 0x300) addPoint(st, PT_TRUE, 0, i, 0);
            else if (kSec[i].state >= 0x200) { addPoint(st, PT_BOSS, 0, i, kSec[i].frame); haveBoss = 1; }
            else if (kMid[st].state && kSec[i].state == kMid[st].state) { addPoint(st, PT_MIDBOSS, 0, i, kSec[i].frame); haveMid = 1; }
            else addPoint(st, PT_PART, ++part, i, kSec[i].frame);
        }
        if (kMid[st].state && !haveMid) addPoint(st, PT_MIDBOSS, 0, -1, 0);
        if (!haveBoss) addPoint(st, PT_BOSS, 0, -1, 0);
    }
}
static void pointName(const Point *p, char *out, size_t n)
{
    switch (p->kind) {
    case PT_START:   snprintf(out, n, "START"); break;
    case PT_PART:    snprintf(out, n, "PART %d", p->part); break;
    case PT_MIDBOSS: snprintf(out, n, "MIDBOSS"); break;
    case PT_TRUE:    snprintf(out, n, "TRUE BOSS"); break;
    default:         snprintf(out, n, "BOSS"); break;
    }
}
/* "PART 3 0:39": the name plus how far into the stage it is */
static void pointLabel(const Point *p, char *out, size_t n)
{
    char nm[16]; pointName(p, nm, sizeof nm);
    if (p->kind == PT_START || !p->frame) snprintf(out, n, "%s", nm);
    else snprintf(out, n, "%s %d:%02d", nm, p->frame / 3600, (p->frame / 60) % 60);
}
static int pointOkIn(const Point *p, int loop) { return p->kind != PT_TRUE || loop == 2; }
static int pointOk(const Point *p) { return pointOkIn(p, cfg.loop); }
/* pick the point of a stage that's the same kind as asked for, or else the stage start */
static void selectPoint(int st, int kind, int part)
{
    int start = 0, boss = -1;
    for (int i = 0; i < g_nPts; i++) {
        const Point *p = &g_pts[i];
        if (p->stage != st) continue;
        if (p->kind == PT_START) start = i;
        if (p->kind == PT_BOSS) boss = i;
        if (pointOk(p) && p->kind == kind && (kind != PT_PART || p->part == part)) { g_sel = i; return; }
    }
    g_sel = kind == PT_TRUE && boss >= 0 ? boss : start;
}
/* previous / next point of the selected stage */
static void stepPoint(int dir)
{
    int st = g_pts[g_sel].stage;
    do g_sel = (g_sel + dir + g_nPts) % g_nPts; while (g_pts[g_sel].stage != st || !pointOk(&g_pts[g_sel]));
}
static void setLoop(int loop)
{
    cfg.loop = loop;
    Point p = g_pts[g_sel];
    selectPoint(p.stage, p.kind, p.part);
}
/* previous / next stage */
static void stepStage(int dir)
{
    Point p = g_pts[g_sel];
    int st = p.stage + dir;
    selectPoint(st < 1 ? 7 : st > 7 ? 1 : st, p.kind, p.part);
}

static void iniSet(const char *key, int v)
{
    char b[16]; snprintf(b, sizeof b, "%d", v);
    WritePrivateProfileStringA("Practice", key, b, g_ini);
}
static void saveSelection(void)
{
    char nm[16];
    const Point *p = &g_pts[g_sel];
    iniSet("Loop", cfg.loop);
    iniSet("Stage", stageLabel(p->stage));
    pointName(p, nm, sizeof nm);
    WritePrivateProfileStringA("Practice", "StartAt", nm, g_ini);
}
static void setReload(int mode)
{
    cfg.reload = mode;
    if (mode) cfg.reloadMode = mode;
    iniSet("ReloadOnHit", mode);
}
static void setAutoFire(int on)
{
    cfg.autoFire = on;
    iniSet("AutoFire", on);
}
static void selectFromIni(int st, const char *at)
{
    int kind = PT_BOSS, part = 0;
    if (!_stricmp(at, "start")) kind = PT_START;
    else if (!_stricmp(at, "midboss")) kind = PT_MIDBOSS;
    else if (!_strnicmp(at, "true", 4)) kind = PT_TRUE;
    else if (!_strnicmp(at, "part", 4)) { kind = PT_PART; part = atoi(at + 4 + (at[4] == ' ')); }
    selectPoint(st, kind, part);
}

static void logf_(const char *fmt, ...)
{
    if (!cfg.log && g_hookInstalled) return;
    char path[MAX_PATH + 32], line[512];
    snprintf(path, sizeof path, "%s\\crs68k_practice.log", g_dir);
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 2, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 3) n = sizeof line - 3;
    line[n++] = '\r'; line[n++] = '\n';
    HANDLE h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h == INVALID_HANDLE_VALUE) return;
    DWORD w; WriteFile(h, line, (DWORD)n, &w, NULL); CloseHandle(h);
}

static const char *keyName(int vk)
{
    static char b[4][8]; static int k;
    char *o = b[k++ & 3];
    if (vk >= VK_F1 && vk <= VK_F24) snprintf(o, 8, "F%d", vk - VK_F1 + 1);
    else if ((vk >= 'A' && vk <= 'Z') || (vk >= '0' && vk <= '9')) snprintf(o, 8, "%c", vk);
    else snprintf(o, 8, "%s", vk == VK_HOME ? "HOME" : vk == VK_END ? "END" : vk == VK_INSERT ? "INS" : vk == VK_DELETE ? "DEL" :
                  vk == VK_BACK ? "BKSP" : vk == VK_OEM_MINUS ? "-" : vk == VK_OEM_PLUS ? "=" :
                  vk == VK_SUBTRACT ? "NUM-" : vk == VK_ADD ? "NUM+" : "NONE");
    return o;
}

static int parseKey(const char *s, int def)
{
    if (!s || !*s) return def;
    if ((s[0] == 'F' || s[0] == 'f') && s[1]) {
        int n = atoi(s + 1);
        if (n >= 1 && n <= 24) return VK_F1 + n - 1;
    }
    if (!s[1]) {
        char c = s[0];
        if (c >= 'a' && c <= 'z') c -= 32;
        if ((c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')) return c;
    }
    if (!_stricmp(s, "NONE")) return 0;
    if (!_stricmp(s, "HOME")) return VK_HOME;
    if (!_stricmp(s, "END")) return VK_END;
    if (!_stricmp(s, "INSERT")) return VK_INSERT;
    if (!_stricmp(s, "DELETE")) return VK_DELETE;
    if (!_stricmp(s, "BACKSPACE")) return VK_BACK;
    if (!_stricmp(s, "MINUS")) return VK_OEM_MINUS;          /* main keyboard - */
    if (!_stricmp(s, "EQUALS")) return VK_OEM_PLUS;          /* main keyboard = */
    if (!_stricmp(s, "NUMMINUS")) return VK_SUBTRACT;
    if (!_stricmp(s, "NUMPLUS")) return VK_ADD;
    return def;
}

static WORD parsePad(const char *s, WORD def)
{
    static const struct { const char *n; WORD b; } t[] = {
        {"LB",0x0100},{"RB",0x0200},{"A",0x1000},{"B",0x2000},{"X",0x4000},{"Y",0x8000},
        {"LS",0x0040},{"RS",0x0080},{"L3",0x0040},{"R3",0x0080},{"START",0x0010},
        {"UP",0x0001},{"DOWN",0x0002},{"LEFT",0x0004},{"RIGHT",0x0008},{"NONE",0}};
    for (size_t i = 0; i < sizeof t / sizeof t[0]; i++) if (!_stricmp(s, t[i].n)) return t[i].b;
    return def;
}

static int clampi(int v, int lo, int hi) { return v < lo ? lo : v > hi ? hi : v; }

static void loadConfig(void)
{
    char buf[64];
    snprintf(g_ini, sizeof g_ini, "%s\\crs68k_practice.ini", g_dir);
    const char *ini = g_ini;
#define GI(sec, key, def) (int)GetPrivateProfileIntA(sec, key, def, ini)
#define GS(sec, key, def) (GetPrivateProfileStringA(sec, key, def, buf, sizeof buf, ini), buf)
    cfg.loop     = clampi(GI("Practice", "Loop", 1), 1, 2);
    int st       = GI("Practice", "Stage", 1);
    st           = (st == 0 || st == 7) ? 7 : clampi(st, 1, 6);
    GS("Practice", "StartAt", "");
    if (!buf[0]) snprintf(buf, sizeof buf, "%s", GI("Practice", "BossOnly", 0) ? "Boss" : "Start");  /* older ini */
    selectFromIni(st, buf);
    cfg.bossBg   = GI("Practice", "BossBackground", 1) != 0;
    cfg.power    = clampi(GI("Practice", "Power", 4), 0, 4);
    cfg.lockPower = GI("Practice", "LockPower", 0) != 0;
    cfg.bombs    = clampi(GI("Practice", "Bombs", 3), 0, 5);
    cfg.shield   = clampi(GI("Practice", "Shield", 1), 0, 1);
    cfg.lives    = clampi(GI("Practice", "Lives", 2), 0, 9);
    cfg.muteki   = GI("Practice", "Invincible", 0) != 0;
    cfg.autoSave = GI("Practice", "AutoSave", GI("Practice", "AutoSaveAtBoss", 1)) != 0;
    cfg.reload   = clampi(GI("Practice", "ReloadOnHit", 1), 0, 2);
    cfg.reloadMode = cfg.reload ? cfg.reload : 1;
    cfg.reloadDelay = clampi(GI("Practice", "ReloadDelay", 20), 1, 300);
    cfg.autoFire = GI("Practice", "AutoFire", GI("Practice", "HoldFire", 1)) != 0;    /* HoldFire: its name up to v4 */
    cfg.speed    = clampi((GI("Practice", "Speed", 100) + 5) / 10 * 10, SPEED_MIN, SPEED_MAX);
    cfg.kSlower   = parseKey(GS("Keys", "Slower", "MINUS"), VK_OEM_MINUS);
    cfg.kFaster   = parseKey(GS("Keys", "Faster", "EQUALS"), VK_OEM_PLUS);
    cfg.kNormal   = parseKey(GS("Keys", "NormalSpeed", "BACKSPACE"), VK_BACK);
    cfg.kSave     = parseKey(GS("Keys", "SaveState", "F5"), VK_F5);
    cfg.kLoad     = parseKey(GS("Keys", "LoadState", "F7"), VK_F7);
    cfg.kPrev     = parseKey(GS("Keys", "PreviousSection", "F8"), VK_F8);
    cfg.kNext     = parseKey(GS("Keys", "NextSection", "F9"), VK_F9);
    cfg.kMuteki   = parseKey(GS("Keys", "ToggleInvincible", "F6"), VK_F6);
    cfg.kLock     = parseKey(GS("Keys", "ToggleLockPower", "F3"), VK_F3);
    cfg.kReload   = parseKey(GS("Keys", "ToggleReloadOnHit", "F4"), VK_F4);
    GS("Keys", "ToggleAutoFire", "");
    cfg.kFire     = buf[0] ? parseKey(buf, VK_F2) : parseKey(GS("Keys", "ToggleHoldFire", "F2"), VK_F2);
    cfg.wasd      = GI("Keys", "WASD", 1) != 0;
    cfg.padEnabled = GI("Pad", "Enabled", 1) != 0;
    cfg.padSave    = parsePad(GS("Pad", "Save", "LB"), 0x0100);
    cfg.padLoad    = parsePad(GS("Pad", "Load", "RB"), 0x0200);
    cfg.padPrev    = parsePad(GS("Pad", "PreviousSection", "LEFT"), 0x0004);
    cfg.padNext    = parsePad(GS("Pad", "NextSection", "RIGHT"), 0x0008);
    cfg.padReload  = parsePad(GS("Pad", "ToggleReloadOnHit", "Y"), 0x8000);
    cfg.padSlower  = parsePad(GS("Pad", "Slower", "DOWN"), 0x0002);
    cfg.padFaster  = parsePad(GS("Pad", "Faster", "UP"), 0x0001);
    cfg.log        = GI("Debug", "Log", 0) != 0;
    cfg.record     = GI("Debug", "RecordSections", 0) != 0;
#undef GI
#undef GS
}

/* ------------------------------------------------------------------------- */
/* Small helpers                                                              */
/* ------------------------------------------------------------------------- */
#define I32(o) (*(int32_t  *)(g_inst + (o)))
#define U32(o) (*(uint32_t *)(g_inst + (o)))
#define I16(o) (*(int16_t  *)(g_inst + (o)))
#define U8(o)  (*(uint8_t  *)(g_inst + (o)))
#define F32(o) (*(float    *)(g_inst + (o)))

static int inRunMode(void) { int m = I32(O_MODE); return m >= 2 && m <= 4; }

/* ------------------------------------------------------------------------- */
/* Game speed                                                                 */
/* ------------------------------------------------------------------------- */
/* The game paces itself either by vsync (displays up to 63 Hz) or with its own timer, which
 * takes its frame rate from one double. For any speed but 100% the main loop is made to use
 * the timer, and that number is changed. The game's logic still runs once per shown frame,
 * so controls and patterns are the same, only slower or faster. */
static const uint8_t kSyncCode[3] = { 0x0f, 0x45, 0xd6 };
static int g_speedOk, g_speedNow = 100, g_speed = 100;    /* g_speedNow: what the timer is set to; g_speed: this run's */

static void applySpeed(int pct)
{
    if (!g_speedOk || pct == g_speedNow) return;
    double *fps = (double *)(g_base + RVA_FPS);
    if (g_speedNow == 100 && *fps != 60.0) return;        /* not what's expected: leave it alone */
    uint8_t *site = g_base + RVA_SYNC_SITE;
    DWORD old;
    if (!VirtualProtect(site, 3, PAGE_EXECUTE_READWRITE, &old)) return;
    if (pct == 100) memcpy(site, kSyncCode, 3); else memset(site, 0x90, 3);
    VirtualProtect(site, 3, old, &old);
    FlushInstructionCache(GetCurrentProcess(), site, 3);
    *fps = 60.0 * pct / 100;
    g_speedNow = pct;
}

/* on-screen message on text row 30 */
static char g_msg[32];
static int  g_msgTimer, g_msgLen, g_msgPending;
static void showMsg(const char *s)
{
    snprintf(g_msg, sizeof g_msg, "%s", s);
    g_msgLen = (int)strlen(g_msg);
    g_msgTimer = 90;
    g_msgPending = 1;
}
static void blankRow(int row, int len)
{
    char b[32];
    if (len > 30) len = 30;
    if (len < 0) len = 0;
    memset(b, ' ', (size_t)len);
    b[len] = 0;
    if (len) fnText(g_inst, 1, row, b);
}
static void blankRow30(int len) { blankRow(30, len); }

/* ------------------------------------------------------------------------- */
/* Save / load                                                                */
/* ------------------------------------------------------------------------- */
static State g_slot;
static int g_runId, g_slotRun = -1;      /* which run the saved state belongs to */

static int allocSlot(State *s)
{
    if (s->blob) return 1;
    size_t n = 0;
    for (size_t i = 0; i < N_RANGES; i++) n += kRanges[i].len;
    s->blob = (uint8_t *)VirtualAlloc(NULL, n, MEM_RESERVE | MEM_COMMIT, PAGE_READWRITE);
    s->blobSize = n;
    return s->blob != NULL;
}

static void saveState(State *s)
{
    if (!allocSlot(s)) { showMsg("SAVE FAILED (MEMORY)"); return; }
    uint8_t *p = s->blob;
    for (size_t i = 0; i < N_RANGES; i++) { memcpy(p, g_inst + kRanges[i].off, kRanges[i].len); p += kRanges[i].len; }
    s->bg0en = U8(O_BG0_ENABLE);
    s->bg1en = U8(O_BG1_ENABLE);
    for (int i = 0; i < N_STREAMS; i++) {
        s->streamCounters[i][0] = U32(O_STREAMS + i * 0x18 + 0);
        s->streamCounters[i][1] = U32(O_STREAMS + i * 0x18 + 4);
    }
    s->bgm = U32(O_BGM);
    s->fadeSpeed = F32(O_FADE_SPEED); s->fadeCur = F32(O_FADE_CUR); s->fadeTarget = F32(O_FADE_TARGET);
    s->valid = 1;
}

static void bgRedrawFromCache(void)
{
    int x0 = I16(O_BG_XBASE);
    for (int L = 0; L < 2; L++)
        for (int r = 0; r < 16; r++)
            for (int c = 0; c < 8; c++) {
                int tile = U8(O_BG_CACHE + L * 0x100 + r * 0x10 + c);
                fnBgTile(g_inst, L, x0 + c * 0x20, (r * 0x20 - 0x21) & 0x1e0, tile);
            }
}

/* called before the logic tick */
static void loadState(const State *s)
{
    const uint8_t *p = s->blob;
    for (size_t i = 0; i < N_RANGES; i++) { memcpy(g_inst + kRanges[i].off, p, kRanges[i].len); p += kRanges[i].len; }
    U8(O_BG0_ENABLE) = s->bg0en;
    U8(O_BG1_ENABLE) = s->bg1en;
    for (int i = 0; i < N_STREAMS; i++) {
        U32(O_STREAMS + i * 0x18 + 0) = s->streamCounters[i][0];
        U32(O_STREAMS + i * 0x18 + 4) = s->streamCounters[i][1];
    }
    /* music: restart the saved track if a different one is playing or it was faded out */
    uint32_t cur = U32(O_BGM);
    if (cur != s->bgm || (F32(O_FADE_CUR) < 0.01f && s->fadeCur >= 0.01f)) {
        if (s->bgm == 0xffffffffu) fnStopBgm(g_inst + O_AUDIO);
        else                      fnPlayBgm(g_inst + O_AUDIO, s->bgm);
    }
    F32(O_FADE_SPEED) = s->fadeSpeed; F32(O_FADE_CUR) = s->fadeCur; F32(O_FADE_TARGET) = s->fadeTarget;
    /* the BG planes live outside the instance: rebuild them from the restored tile cache */
    bgRedrawFromCache();
    /* the text plane also lives outside: clear it now, HUD is redrawn after the tick */
    U8(O_TEXT_CLEAR) = 1;
}

/* called after the logic tick on the frame a state was loaded */
static void redrawTextAfterLoad(void)
{
    fnHudScore(g_inst);
    fnHudStock(g_inst);
    int fps = I32(O_FPS_MON);
    if (fps == 1) fnText(g_inst, 0, 0x1f, (const char *)(g_base + RVA_STR_FPSOFF));
    if (fps == 2) fnText(g_inst, 0, 0x1f, (const char *)(g_base + RVA_STR_FPSON));
    if (I32(O_SCENE) == SCENE_INGAME && I32(O_PAUSED))
        fnText(g_inst, 0xd, 0x10, (const char *)(g_base + RVA_STR_PAUSE));
    /* stage intro caption */
    if (I16(O_STAGE_STATE) == 0x100) {
        int t = I16(O_STAGE_TIMER), st = I32(O_STAGE) & 0xf;
        char b[16];
        if (st == 15) { if (t > 0x30 && t <= 0xc0) fnText(g_inst, 0xb, 0xe, "SHOW TIME!!"); }
        else if (st == 7 || st == 0) { if (t > 0 && t <= 0xc0) fnText(g_inst, 0xc, 0xe, "STAGE 0"); }
        else if (t > 0x30 && t <= 0xc0) { snprintf(b, sizeof b, "STAGE %d", st); fnText(g_inst, 0xc, 0xe, b); }
    }
}

/* ------------------------------------------------------------------------- */
/* Practice helpers                                                           */
/* ------------------------------------------------------------------------- */
static void bgTeleportToLoop(void)
{
    for (int L = 0; L < 2; L++) {
        int16_t start = I16(O_BG_LOOPSTART + 2 * L);
        I32(O_BG_POSY + 4 * L) = 0;
        I16(O_BG_ROWCNT + 2 * L) = 0;
        I16(O_BG_ROWPTR + 2 * L) = (int16_t)(start * 32);
    }
    fnBgFull(g_inst);
    I32(O_BG0_DISP_Y) = 0;
    I32(O_BG1_DISP_Y) = 0;
}

/* The title screen's first two items, drawn over the game's own START and CONTINUE. */
static void titleItems(void)
{
    fnText(g_inst, 12, 18, "START NEW RUN");
    fnText(g_inst, 12, 20, "PRACTICE");
}

static const char *reloadName(void)
{ return cfg.reload == 0 ? "NO" : cfg.reload == 1 ? "YES" : "DEATH ONLY"; }

/* ------------------------------------------------------------------------- */
/* Input                                                                      */
/* ------------------------------------------------------------------------- */
typedef struct { WORD wButtons; BYTE lt, rt; SHORT lx, ly, rx, ry; } XGamepad;
typedef struct { DWORD packet; XGamepad pad; } XState;
typedef DWORD (WINAPI *FnXInputGetState)(DWORD, XState *);
static FnXInputGetState pXInputGetState;
static int g_xinputTried;

static int g_inited;
static int g_keyPrev[256];
static WORD g_padPrev;

static int isForeground(void)
{
    HWND h = GetForegroundWindow();
    DWORD pid = 0;
    if (!h) return 0;
    GetWindowThreadProcessId(h, &pid);
    return pid == GetCurrentProcessId();
}

static int keyEdge(int vk, int fg)
{
    if (!vk) return 0;
    int down = fg && (GetAsyncKeyState(vk) & 0x8000) != 0;
    int edge = down && !g_keyPrev[vk];
    g_keyPrev[vk] = down;
    return edge;
}

/* like keyEdge, and repeats while the key is held */
static int keyRepeat(int vk, int fg)
{
    static int held[256];
    if (!vk) return 0;
    int down = fg && (GetAsyncKeyState(vk) & 0x8000) != 0;
    held[vk] = down ? held[vk] + 1 : 0;
    return held[vk] == 1 || (held[vk] > 24 && held[vk] % 6 == 0);
}

static int g_padSlot = -1, g_padScanCountdown;
static WORD padButtons(int fg)
{
    if (!cfg.padEnabled) return 0;
    if (!g_xinputTried) {
        g_xinputTried = 1;
        HMODULE m = GetModuleHandleA("xinput1_4.dll");
        if (!m) m = LoadLibraryA("xinput1_4.dll");
        if (m) pXInputGetState = (FnXInputGetState)GetProcAddress(m, "XInputGetState");
    }
    if (!pXInputGetState) return 0;
    XState s;
    if (g_padSlot < 0) {
        /* polling empty slots is slow, so only rescan about once a second */
        if (g_padScanCountdown-- > 0) return 0;
        g_padScanCountdown = 60;
        for (DWORD i = 0; i < 4; i++)
            if (pXInputGetState(i, &s) == ERROR_SUCCESS) { g_padSlot = (int)i; break; }
        if (g_padSlot < 0) return 0;
    }
    if (pXInputGetState((DWORD)g_padSlot, &s) != ERROR_SUCCESS) { g_padSlot = -1; return 0; }
    /* the left stick counts as the D-pad: the game can be set up to move with either one.
     * It has to come back further than it went, so a shaky stick doesn't repeat. */
    static WORD stick;
    int on = 20000, off = 12000;
    WORD d = 0;
    if (s.pad.ly >  ((stick & 1) ? off : on)) d |= 0x0001;
    if (s.pad.ly < -((stick & 2) ? off : on)) d |= 0x0002;
    if (s.pad.lx < -((stick & 4) ? off : on)) d |= 0x0004;
    if (s.pad.lx >  ((stick & 8) ? off : on)) d |= 0x0008;
    stick = d;
    return fg ? (WORD)(s.pad.wButtons | d) : 0;
}

/* ------------------------------------------------------------------------- */
/* The hook                                                                   */
/* ------------------------------------------------------------------------- */
static int g_practiceRun, g_tainted, g_autoSavedThisRun, g_pendingAutoSave;
static uint32_t g_prevBgm;
static int g_jumpPending, g_bgTeleportArmed;
static int g_reloadCountdown;
static Point g_runPoint;
static int g_menuOpen, g_menuSel, g_forcePractice;
static int g_firePulse;                 /* frames, for auto-fire without the game's rapid fire */
static int g_contStage, g_contKeep;     /* the game's CONTINUE stage before a practice run, and whether to put it back */
static int g_pauseRows;                 /* the pause menu is on the screen */
static int g_skipIntro, g_gotoLabel;    /* changing sections: run through the stage intro at once; say where we are */
static int g_enterEdge;                 /* Enter was just pressed */

/* ------------------------------------------------------------------------- */
/* Practice menu                                                              */
/* ------------------------------------------------------------------------- */
/* Read from the game's own input, so any controller the game knows works. */
static int heldRepeat(uint32_t off, int delay, int every)
{
    int t = I32(off);
    return t == 1 || (t > delay && (t % every) == 0);
}
static void sound(unsigned n) { fnPlaySe(g_inst + O_AUDIO, n); }
#define SE_MOVE  0x141
#define SE_OK    0x140
#define SE_START 0x104

enum { MI_START, MI_LOOP, MI_STAGE, MI_POINT, MI_RELOAD, MI_SPEED, MI_MUTEKI, MI_FIRE,
       MI_POWER, MI_LOCK, MI_BOMBS, MI_SHIELD, MI_LIVES, MI_EXIT, MI_COUNT };
static const char *const kMenuLabel[MI_COUNT] = {
    "START PRACTICE", "LOOP", "STAGE", "START AT", "RELOAD ON HIT", "GAME SPEED", "INVINCIBLE", "AUTO-FIRE",
    "POWER", "LOCK POWER", "BOMBS", "SHIELD", "EXTRA LIVES", "BACK TO TITLE" };

static void menuValue(int item, char *o, size_t n)
{
    const Point *p = &g_pts[g_sel];
    o[0] = 0;
    switch (item) {
    case MI_LOOP:   snprintf(o, n, "%d", cfg.loop); break;
    case MI_STAGE:  snprintf(o, n, "%d", stageLabel(p->stage)); break;
    case MI_POINT:  pointLabel(p, o, n); break;
    case MI_RELOAD: snprintf(o, n, "%s", reloadName()); break;
    case MI_SPEED:  snprintf(o, n, "%d%%", cfg.speed); break;
    case MI_MUTEKI: snprintf(o, n, cfg.muteki ? "ON" : "OFF"); break;
    case MI_FIRE:   snprintf(o, n, cfg.autoFire ? "ON" : "OFF"); break;
    case MI_POWER:  snprintf(o, n, cfg.power == 4 ? "4 MAX" : "%d", cfg.power); break;
    case MI_LOCK:   snprintf(o, n, cfg.lockPower ? "ON" : "OFF"); break;
    case MI_BOMBS:  snprintf(o, n, "%d", cfg.bombs); break;
    case MI_SHIELD: snprintf(o, n, cfg.shield ? "ON" : "OFF"); break;
    case MI_LIVES:  snprintf(o, n, "%d", cfg.lives); break;
    }
}
static void menuHint(int item, char *o, size_t n)
{
    o[0] = 0;
    switch (item) {
    case MI_START:  snprintf(o, n, "IN GAME: %s SAVE  %s LOAD", keyName(cfg.kSave), keyName(cfg.kLoad)); break;
    case MI_POINT:  snprintf(o, n, "TIME = HOW FAR INTO THE STAGE"); break;
    case MI_RELOAD:
        if (cfg.reload == 2) snprintf(o, n, "SHIELD HITS DON'T RELOAD (%s)", keyName(cfg.kReload));
        else snprintf(o, n, "IN GAME: %s SWITCHES THIS", keyName(cfg.kReload));
        break;
    case MI_SPEED:  snprintf(o, n, "IN GAME: %s SLOWER  %s FASTER", keyName(cfg.kSlower), keyName(cfg.kFaster)); break;
    case MI_MUTEKI: snprintf(o, n, "IN GAME: %s SWITCHES THIS", keyName(cfg.kMuteki)); break;
    case MI_FIRE:   snprintf(o, n, "ALSO IN NEW RUNS. SWITCH: %s", keyName(cfg.kFire)); break;
    case MI_LOCK:   snprintf(o, n, "ITEMS AND DYING DON'T CHANGE IT"); break;
    case MI_POWER: case MI_BOMBS: case MI_SHIELD: case MI_LIVES:
                    snprintf(o, n, "WHAT YOU START PRACTICE WITH"); break;
    }
}
static int wrap(int v, int lo, int hi) { return v < lo ? hi : v > hi ? lo : v; }
static void menuChange(int item, int dir)
{
    switch (item) {
    case MI_LOOP:   setLoop(3 - cfg.loop); saveSelection(); break;
    case MI_STAGE:  stepStage(dir); saveSelection(); break;
    case MI_POINT:  stepPoint(dir); saveSelection(); break;
    case MI_RELOAD: setReload(wrap(cfg.reload - dir, 0, 2)); break;     /* YES, NO, DEATH ONLY */
    case MI_SPEED:  cfg.speed = clampi(cfg.speed + 10 * dir, SPEED_MIN, SPEED_MAX); iniSet("Speed", cfg.speed); break;
    case MI_MUTEKI: cfg.muteki = !cfg.muteki; iniSet("Invincible", cfg.muteki); break;
    case MI_FIRE:   setAutoFire(!cfg.autoFire); break;
    case MI_POWER:  cfg.power = wrap(cfg.power + dir, 0, 4); iniSet("Power", cfg.power); break;
    case MI_LOCK:   cfg.lockPower = !cfg.lockPower; iniSet("LockPower", cfg.lockPower); break;
    case MI_BOMBS:  cfg.bombs = wrap(cfg.bombs + dir, 0, 5); iniSet("Bombs", cfg.bombs); break;
    case MI_SHIELD: cfg.shield = !cfg.shield; iniSet("Shield", cfg.shield); break;
    case MI_LIVES:  cfg.lives = wrap(cfg.lives + dir, 0, 9); iniSet("Lives", cfg.lives); break;
    default: return;
    }
    sound(SE_MOVE);
}
/* one full-width text row, so it always covers what was there before */
static void textRow(int row, const char *t)
{
    char b[40];
    snprintf(b, sizeof b, "%-31.31s", t);
    fnText(g_inst, 1, row, b);
}
static void menuRow(int row, int sel, const char *label, const char *value)
{
    char lab[20], t[64];
    snprintf(lab, sizeof lab, "%s", label);
    if (sel) for (char *c = lab; *c; c++) if (*c >= 'A' && *c <= 'Z') *c += 32;       /* small letters are the orange font */
    if (value[0]) snprintf(t, sizeof t, sel ? "%c %-14s<%s>" : "%c %-14s %s", sel ? 5 : ' ', lab, value);
    else          snprintf(t, sizeof t, "%c %s", sel ? 5 : ' ', lab);
    textRow(row, t);
}
static void menuDraw(void)
{
    char v[32], t[64];
    textRow(0, "PRACTICE MENU");
    for (int i = 0; i < MI_COUNT; i++) {
        menuValue(i, v, sizeof v);
        menuRow(2 + i * 2, i == g_menuSel, kMenuLabel[i], v);
    }
    menuHint(g_menuSel, t, sizeof t);
    textRow(30, t);
}
static void menuOpen(void)
{
    g_menuOpen = 1;
    U32(O_TEXT_COUNT) = 0;
    U8(O_TEXT_CLEAR) = 1;
}
/* back to the title: make the game set its title screen up again */
static void menuClose(void)
{
    g_menuOpen = 0;
    I32(O_SCENE_TIMER) = -1;
    I32(O_TITLE_IDLE) = 0;
}
/* one frame of the menu; the game's own title logic doesn't run meanwhile */
static void menuFrame(void)
{
    U32(O_SPRITES) = 0;                       /* no logo behind the text */
    if (heldRepeat(O_IN_UP, 16, 4))   { g_menuSel = wrap(g_menuSel - 1, 0, MI_COUNT - 1); sound(SE_MOVE); }
    if (heldRepeat(O_IN_DOWN, 16, 4) || heldRepeat(O_IN_SELECT, 16, 4)) { g_menuSel = wrap(g_menuSel + 1, 0, MI_COUNT - 1); sound(SE_MOVE); }
    if (heldRepeat(O_IN_LEFT, 20, 5))  menuChange(g_menuSel, -1);
    if (heldRepeat(O_IN_RIGHT, 20, 5)) menuChange(g_menuSel, +1);
    int shot = I32(O_IN_SHOT) == 1, start = I32(O_IN_START) == 1, bomb = I32(O_IN_BOMB) == 1;
    if ((start && g_menuSel != MI_EXIT) || (shot && g_menuSel == MI_START)) {
        /* what the title's START does, but as a practice run */
        menuClose();
        g_forcePractice = 1;
        I32(O_MODE) = 2;
        I32(O_SCENE) = SCENE_START;
        sound(SE_START);
        return;
    }
    if (bomb || ((start || shot) && g_menuSel == MI_EXIT)) {
        menuClose();
        sound(SE_OK);
        return;
    }
    if (shot) menuChange(g_menuSel, +1);
    menuDraw();
}

/* ------------------------------------------------------------------------- */
/* Changing sections during a practice run                                    */
/* ------------------------------------------------------------------------- */
/* the section being played right now */
static int currentPoint(int *loop)
{
    int stage = I32(O_STAGE), st = stage & 0xf, ss = I16(O_STAGE_STATE), best = -1;
    *loop = stage & 0x10 ? 2 : 1;
    for (int i = 0; i < g_nPts; i++) {
        const Point *p = &g_pts[i];
        if (g_jumpPending || st > 7) {                                  /* not there yet; SHOW TIME */
            if (p->stage == g_runPoint.stage && p->kind == g_runPoint.kind && p->part == g_runPoint.part) best = i;
            continue;
        }
        /* a stage's points are in the order they're played, and so are the script's state numbers */
        int from = p->kind == PT_START ? 0 : p->sec >= 0 ? kSec[p->sec].state : p->kind == PT_BOSS ? 0x200 : kMid[p->stage].state;
        if (p->stage == st && pointOkIn(p, *loop) && ss >= from) best = i;
    }
    return best < 0 ? 0 : best;
}
/* previous / next section, on into the next stage and the other loop */
static void stepSection(int *loop, int *pt, int dir)
{
    do {
        *pt += dir;
        if (*pt < 0)            { *pt = g_nPts - 1; *loop = 3 - *loop; }
        else if (*pt >= g_nPts) { *pt = 0;          *loop = 3 - *loop; }
    } while (!pointOkIn(&g_pts[*pt], *loop));
}
/* start of the previous / next stage */
static void stepSectionStage(int *loop, int *pt, int dir)
{
    int st = g_pts[*pt].stage + dir;
    if (st < 1 || st > 7) { st = st < 1 ? 7 : 1; *loop = 3 - *loop; }
    for (*pt = 0; g_pts[*pt].stage != st || g_pts[*pt].kind != PT_START; ++*pt) ;
}
/* What START PRACTICE does with this section picked, from the middle of a run.
 * The rest of this frame's logic then starts it. */
static void gotoSection(int loop, int pt)
{
    cfg.loop = loop;
    g_sel = pt;
    saveSelection();
    g_forcePractice = 1;
    g_skipIntro = g_pts[pt].kind != PT_START;
    g_gotoLabel = 1;
    I32(O_MODE) = 2;
    I32(O_SCENE) = SCENE_START;
    I32(O_SCENE_TIMER) = -1;
    U32(O_TEXT_COUNT) = 0;
    U8(O_TEXT_CLEAR) = 1;
    g_pauseRows = 0;
    sound(SE_OK);
}
static void showSection(void)
{
    char nm[16], m[32];
    pointName(&g_runPoint, nm, sizeof nm);
    snprintf(m, sizeof m, "STAGE %d-%d %s", cfg.loop, stageLabel(g_runPoint.stage), nm);
    showMsg(m);
    g_gotoLabel = 0;
}

/* ------------------------------------------------------------------------- */
/* Pause menu (practice runs only)                                            */
/* ------------------------------------------------------------------------- */
#define PAUSE_TITLE 4       /* the game's own "PAUSE" is on row 16, under one of the lines */
#define PAUSE_ROW0  6
#define PAUSE_HINT  26
#define PAUSE_KEYS  28
enum { PI_RESUME, PI_SECTION, PI_STAGE, PI_RELOAD, PI_SPEED, PI_MUTEKI, PI_FIRE,
       PI_POWER, PI_LOCK, PI_QUIT, PI_COUNT };
static const char *const kPauseLabel[PI_COUNT] = {
    "RESUME", "SECTION", "STAGE", "RELOAD ON HIT", "GAME SPEED", "INVINCIBLE", "AUTO-FIRE",
    "POWER", "LOCK POWER", "QUIT TO TITLE" };
static int g_pmOpen, g_pmSel, g_pmLoop, g_pmPt;

static void setPower(int level)
{
    I16(O_POWER) = (int16_t)level;
    fnSetPower(g_inst, level);
}
/* Switched on during a run, the lock takes the power the ship has now. That's also the one
 * to start with from then on, so that it stays the same after a reload or in another section. */
static void toggleLock(void)
{
    if (!cfg.lockPower) { cfg.power = clampi(I16(O_POWER), 0, 4); iniSet("Power", cfg.power); }
    menuChange(MI_LOCK, +1);
}

static void pauseSync(void)
{
    if (g_pmOpen) return;
    g_pmOpen = 1;
    g_pmSel = PI_RESUME;
    g_pmPt = currentPoint(&g_pmLoop);
}
static void pauseChange(int item, int dir)
{
    switch (item) {
    case PI_SECTION: stepSection(&g_pmLoop, &g_pmPt, dir); sound(SE_MOVE); break;
    case PI_STAGE:   stepSectionStage(&g_pmLoop, &g_pmPt, dir); sound(SE_MOVE); break;
    case PI_RELOAD:  menuChange(MI_RELOAD, dir); g_reloadCountdown = 0; break;
    case PI_SPEED:   if (g_speedOk) { menuChange(MI_SPEED, dir); g_speed = cfg.speed; } break;
    case PI_MUTEKI:  cfg.muteki = I32(O_MUTEKI) != 0; menuChange(MI_MUTEKI, dir); I32(O_MUTEKI) = cfg.muteki; break;
    case PI_FIRE:    menuChange(MI_FIRE, dir); break;
    case PI_POWER:   cfg.power = I16(O_POWER); menuChange(MI_POWER, dir); setPower(cfg.power); break;
    case PI_LOCK:    toggleLock(); break;
    }
}
/* one frame of input, before the game's own logic (which does nothing but wait for START) */
static void pauseInput(void)
{
    pauseSync();
    if (heldRepeat(O_IN_UP, 16, 4))    { g_pmSel = wrap(g_pmSel - 1, 0, PI_COUNT - 1); sound(SE_MOVE); }
    if (heldRepeat(O_IN_DOWN, 16, 4))  { g_pmSel = wrap(g_pmSel + 1, 0, PI_COUNT - 1); sound(SE_MOVE); }
    if (heldRepeat(O_IN_LEFT, 20, 5))  pauseChange(g_pmSel, -1);
    if (heldRepeat(O_IN_RIGHT, 20, 5)) pauseChange(g_pmSel, +1);
    if (I32(O_IN_SHOT) != 1 && !g_enterEdge) return;
    switch (g_pmSel) {
    case PI_RESUME:  I32(O_IN_START) = 1; break;                         /* as if START had been pressed */
    case PI_SECTION:
    case PI_STAGE:   gotoSection(g_pmLoop, g_pmPt); break;
    case PI_QUIT:                                                        /* what holding START+SELECT does */
        I32(O_SCENE) = SCENE_TO_TITLE;
        I32(O_SCENE_TIMER) = -1;
        sound(SE_OK);
        break;
    default:         pauseChange(g_pmSel, +1);
    }
}
static void pauseDraw(void)
{
    char v[32], t[40];
    pauseSync();
    textRow(PAUSE_TITLE, "  pause");
    for (int i = 0; i < PI_COUNT; i++) {
        v[0] = 0;
        switch (i) {
        case PI_SECTION: pointLabel(&g_pts[g_pmPt], v, sizeof v); break;
        case PI_STAGE:   snprintf(v, sizeof v, "%d-%d", g_pmLoop, stageLabel(g_pts[g_pmPt].stage)); break;
        case PI_RELOAD:  snprintf(v, sizeof v, "%s", reloadName()); break;
        case PI_SPEED:   snprintf(v, sizeof v, "%d%%", g_speed); break;
        case PI_MUTEKI:  snprintf(v, sizeof v, I32(O_MUTEKI) ? "ON" : "OFF"); break;
        case PI_FIRE:    snprintf(v, sizeof v, cfg.autoFire ? "ON" : "OFF"); break;
        case PI_POWER:   snprintf(v, sizeof v, I16(O_POWER) == 4 ? "4 MAX" : "%d", I16(O_POWER)); break;
        case PI_LOCK:    menuValue(MI_LOCK, v, sizeof v); break;
        }
        menuRow(PAUSE_ROW0 + i * 2, i == g_pmSel, kPauseLabel[i], v);
    }
    t[0] = 0;
    switch (g_pmSel) {
    case PI_SECTION:
    case PI_STAGE:  snprintf(t, sizeof t, "SHOT OR ENTER: GO THERE"); break;
    case PI_RELOAD: snprintf(t, sizeof t, "KEY: %s", keyName(cfg.kReload)); break;
    case PI_SPEED:  snprintf(t, sizeof t, "KEYS: %s SLOWER  %s FASTER", keyName(cfg.kSlower), keyName(cfg.kFaster)); break;
    case PI_MUTEKI: snprintf(t, sizeof t, "KEY: %s", keyName(cfg.kMuteki)); break;
    case PI_FIRE:   snprintf(t, sizeof t, "KEY: %s", keyName(cfg.kFire)); break;
    case PI_POWER:  snprintf(t, sizeof t, "ALSO WHAT YOU START WITH"); break;
    case PI_LOCK:   snprintf(t, sizeof t, "KEY: %s", keyName(cfg.kLock)); break;
    default:        snprintf(t, sizeof t, "%s PREVIOUS  %s NEXT SECTION", keyName(cfg.kPrev), keyName(cfg.kNext)); break;
    }
    textRow(PAUSE_HINT, t);
    snprintf(t, sizeof t, "%s SAVE  %s LOAD STATE", keyName(cfg.kSave), keyName(cfg.kLoad));
    textRow(PAUSE_KEYS, t);
    g_pauseRows = 1;
}
static void pauseErase(void)
{
    for (int r = PAUSE_TITLE; r <= PAUSE_KEYS; r += 2) textRow(r, "");
    g_pauseRows = 0;
}

/* The game's input poll, right before the frame's logic. W/A/S/D are added to the four
 * directions here, where the arrow keys, number pad and controller come together, so the ship,
 * the menus and the replay recorder can't tell them apart. On name entry they stay letters.
 * Enter is added to START in the menus, all of which take START for a yes. During play and replays
 * it isn't, so it can't pause them, and name entry has its own use for it. */
int64_t hookPoll(int32_t *in)
{
    static const uint8_t kWasd[4] = { 0x11, 0x1f, 0x1e, 0x20 };    /* W S A D: up, down, left, right */
    static uint8_t held[4];                                        /* still down since before name entry */
    static int enterHeld, enterSpent;                              /* spent: still down from where it wasn't START */
    int64_t ret = fnPoll(in);
    if ((uint8_t *)in != g_inst + O_BUTTONS || !g_inited) return ret;
    const int32_t *keys = in + 8;
    /* after a replay or the attract demo, the name entry screen only shows the scores: that's a menu */
    int scene = I32(O_SCENE), naming = scene == SCENE_NAME && inRunMode();
    for (int i = 0; cfg.wasd && i < 4; i++) {
        int32_t *key = &in[8 + kWasd[i]];
        if (!naming) {
            held[i] = *key != 0;
            if (*key) in[i] = 1;
        } else if (!*key) held[i] = 0;
        else if (held[i]) *key = 0;                                /* don't type a letter that was held for steering */
    }
    int alt = keys[DIK_LALT] || keys[DIK_RALT];                    /* Alt+Enter is for the window */
    int mode = I32(O_MODE);
    int playing = (scene == SCENE_START || scene == SCENE_INGAME) && mode != MODE_DEMO;
    /* a replay is like play: Enter shouldn't pause it. But once it's paused, that's a menu (RESUME / QUIT). */
    if (mode == MODE_REPLAY) playing = scene >= SCENE_START && scene <= SCENE_GAMEOVER && !I32(O_REPLAY_PAUSE);
    enterHeld = keys[DIK_ENTER] || keys[DIK_NUMENTER] ? enterHeld + 1 : 0;
    g_enterEdge = enterHeld == 1 && !alt;
    if (!enterHeld) enterSpent = 0;
    else if (naming || playing || alt) enterSpent = 1;
    else if (!enterSpent) in[6] = 1;
    return ret;
}

/* One tick of the game. live = 0: an extra one within the same frame, with nothing pressed. */
static int64_t tick(uint8_t *inst, int live)
{
    int eSave = 0, eLoad = 0, ePrev = 0, eNext = 0, eMuteki = 0, eLock = 0, eReload = 0, eFire = 0, eSlower = 0, eFaster = 0, eNormal = 0;
    if (live) {
        int fg = isForeground();
        eSave   = keyEdge(cfg.kSave, fg);
        eLoad   = keyEdge(cfg.kLoad, fg);
        ePrev   = keyEdge(cfg.kPrev, fg);
        eNext   = keyEdge(cfg.kNext, fg);
        eMuteki = keyEdge(cfg.kMuteki, fg);
        eLock   = keyEdge(cfg.kLock, fg);
        eReload = keyEdge(cfg.kReload, fg);
        eFire   = keyEdge(cfg.kFire, fg);
        eSlower = keyRepeat(cfg.kSlower, fg);
        eFaster = keyRepeat(cfg.kFaster, fg);
        eNormal = keyEdge(cfg.kNormal, fg);
        WORD pad = padButtons(fg);
        WORD now = pad & 0x0020 /* BACK */ ? pad & ~g_padPrev : 0;      /* just pressed with BACK held */
        g_padPrev = pad;
        if (now & cfg.padSave) eSave = 1;
        if (now & cfg.padLoad) eLoad = 1;
        if (g_practiceRun && inRunMode() && I32(O_SCENE) != SCENE_MENU) {
            if (now & cfg.padPrev) ePrev = 1;
            if (now & cfg.padNext) eNext = 1;
            if (now & cfg.padReload) eReload = 1;
            if (now & cfg.padSlower) eSlower = 1;
            if (now & cfg.padFaster) eFaster = 1;
        }
    }

    /* ---- pause menu and section keys: these can move on to another scene, so they come first ---- */
    if (g_practiceRun && inRunMode()) {
        int sc = I32(O_SCENE);
        if (sc == SCENE_INGAME && I32(O_PAUSED)) {
            /* BACK is held for a combination: its Left/Right/Up/Down aren't for the menu */
            if (live && !(g_padPrev & 0x0020)) pauseInput();
        } else g_pmOpen = 0;
        if ((ePrev || eNext) && (sc == SCENE_INGAME || sc == SCENE_GAMEOVER) && I32(O_SCENE) == sc) {
            int loop, pt = currentPoint(&loop);
            stepSection(&loop, &pt, eNext ? +1 : -1);
            gotoSection(loop, pt);
        }
    }

    int sceneBefore = I32(O_SCENE);
    int ssBefore = I16(O_STAGE_STATE);
    int shieldBefore = I16(O_SHIELD), deadBefore = I16(O_DEAD);
    int loadedThisFrame = 0, startedThisFrame = 0;

    int modeBefore = I32(O_MODE);
    int inRun = inRunMode() && (sceneBefore == SCENE_INGAME || sceneBefore == SCENE_GAMEOVER);
    int inPractice = inRun && g_practiceRun;        /* a normal run has no practice keys at all */
    if (sceneBefore != SCENE_MENU) g_menuOpen = 0;

    /* ---- settings keys: auto-fire anywhere, the rest in practice runs and the practice menu ---- */
    if (eFire && (inRun || sceneBefore == SCENE_MENU)) {
        setAutoFire(!cfg.autoFire);
        if (inRun) showMsg(cfg.autoFire ? "AUTO-FIRE: ON" : "AUTO-FIRE: OFF");
        else { I32(O_TITLE_IDLE) = 0; sound(SE_MOVE); }      /* idle: keep the attract demo from starting */
    }
    if (eReload && (inPractice || g_menuOpen)) {
        setReload(cfg.reload ? 0 : cfg.reloadMode);
        g_reloadCountdown = 0;
        if (inRun) showMsg(cfg.reload == 0 ? "RELOAD ON HIT: OFF" : cfg.reload == 2 ? "RELOAD ON DEATH: ON" : "RELOAD ON HIT: ON");
        else sound(SE_MOVE);
    }
    if ((eSlower || eFaster || eNormal) && g_speedOk && (inPractice || g_menuOpen)) {
        int v = inRun ? g_speed : cfg.speed;
        v = eNormal ? 100 : clampi(v + (eFaster ? 10 : 0) - (eSlower ? 10 : 0), SPEED_MIN, SPEED_MAX);
        if (inRun) {
            char m[24]; snprintf(m, sizeof m, "SPEED %d%%", v);
            g_speed = v;
            showMsg(m);
        } else sound(SE_MOVE);
        cfg.speed = v;
        iniSet("Speed", v);
    }
    if (eMuteki && (inPractice || g_menuOpen)) {
        int on = !(inRun ? I32(O_MUTEKI) : cfg.muteki);
        if (inRun) {
            I32(O_MUTEKI) = on;
            showMsg(on ? "INVINCIBLE: ON" : "INVINCIBLE: OFF");
        } else sound(SE_MOVE);
        cfg.muteki = on;
        iniSet("Invincible", on);
    }

    if (eLock && g_menuOpen) menuChange(MI_LOCK, +1);
    if (eLock && inPractice && sceneBefore == SCENE_INGAME) {
        char m[32];
        toggleLock();
        if (cfg.lockPower) snprintf(m, sizeof m, "POWER LOCKED AT %d", cfg.power);
        else               snprintf(m, sizeof m, "POWER LOCK: OFF");
        showMsg(m);
    }

    if (g_menuOpen) {
        menuFrame();
        return 0;
    }

    /* ---- a run is starting ---- */
    if (sceneBefore == SCENE_START && inRunMode()) {
        startedThisFrame = 1;
        g_runId++;
        g_firePulse = 0;
        g_practiceRun = g_forcePractice;
        g_forcePractice = 0;
        g_speed = g_practiceRun ? cfg.speed : 100;
        g_tainted = g_practiceRun;
        g_pauseRows = 0;
        g_autoSavedThisRun = 0;
        g_pendingAutoSave = 0;
        I32(O_MUTEKI) = g_practiceRun && cfg.muteki;
        I32(O_BOSS_ONLY) = 0;
        g_jumpPending = g_practiceRun && g_pts[g_sel].kind != PT_START;
        g_bgTeleportArmed = 0;
        g_reloadCountdown = 0;
        g_runPoint = g_pts[g_sel];
        if (g_practiceRun) {
            /* use the game's own CONTINUE path, which starts at O_CONT_STAGE */
            I32(O_MODE) = 3;
            if (!g_contKeep) { g_contStage = I32(O_CONT_STAGE); g_contKeep = 1; }
            I32(O_CONT_STAGE) = g_runPoint.stage | (cfg.loop == 2 ? 0x10 : 0);
        }
    }

    /* ---- save / load ---- */
    if (g_pendingAutoSave && sceneBefore == SCENE_INGAME && inRunMode()) {
        g_pendingAutoSave = 0;
        saveState(&g_slot);
        g_slotRun = g_runId;
        if (g_gotoLabel) showSection();
        else {
        /* also a reminder of anything that makes this run unusual */
        char m[32], sp[8] = "";
        if (g_speed != 100) snprintf(sp, sizeof sp, " %d%%", g_speed);
        if (I32(O_MUTEKI)) snprintf(m, sizeof m, "AUTO-SAVED INVINCIBLE%s", sp);
        else if (sp[0]) snprintf(m, sizeof m, "AUTO-SAVED SPEED%s", sp);
        else snprintf(m, sizeof m, "STATE AUTO-SAVED");
        showMsg(m);
        }
        logf_("auto-saved: stage %x state %x timer %d", I32(O_STAGE), I16(O_STAGE_STATE), I16(O_STAGE_TIMER));
    }
    if (eSave && g_practiceRun) {
        if (sceneBefore == SCENE_INGAME && inRunMode()) {
            saveState(&g_slot);
            g_slotRun = g_runId;
            showMsg("STATE SAVED");
            logf_("saved: stage %x state %x timer %d", I32(O_STAGE), I16(O_STAGE_STATE), I16(O_STAGE_TIMER));
        } else if (inRunMode()) {
            showMsg("CAN'T SAVE NOW");
        }
    }
    if (!g_practiceRun) eLoad = 0;
    int autoReload = 0;
    if (g_reloadCountdown > 0 && --g_reloadCountdown == 0 && g_slot.valid &&
        (sceneBefore == SCENE_INGAME || sceneBefore == SCENE_GAMEOVER) && inRunMode()) {
        eLoad = 1;
        autoReload = 1;
    }
    if (eLoad) {
        if (!g_slot.valid) {
            if (inRunMode()) showMsg("NO STATE SAVED");
        } else if ((sceneBefore == SCENE_INGAME || sceneBefore == SCENE_GAMEOVER) && inRunMode()) {
            loadState(&g_slot);
            loadedThisFrame = 1;
            g_firePulse = 0;
            g_slotRun = g_runId;
            g_tainted = 1;
            g_pendingAutoSave = 0;
            g_reloadCountdown = 0;
            showMsg(autoReload ? "RELOADED" : "STATE LOADED");
            logf_("loaded: stage %x state %x timer %d", I32(O_STAGE), I16(O_STAGE_STATE), I16(O_STAGE_TIMER));
        }
    }

    /* ---- auto-fire: the game reads this frame's buttons inside the tick, after this point,
     * for both gameplay and the replay recorder, so replays stay valid ---- */
    if (live && cfg.autoFire && inRunMode() && I32(O_SCENE) == SCENE_INGAME) {
        /* With AUTO RAPID FIRE on, a held button is enough. With it off (a new install) a held button
         * fires only once, so press it anew every 8 frames, which is what the rapid fire does. */
        I32(O_BTN_SHOT) = I32(O_RAPID) == 2 ? 1 : (g_firePulse & 7) == 0;
        g_firePulse++;
    }

    /* ---- the game's own logic for this frame ---- */
    int64_t ret = fnLogic(inst);
    if (ret != 0) return ret;

    int scene = I32(O_SCENE);

    /* ---- title screen ---- */
    if (sceneBefore == SCENE_MENU) {
        if (scene == SCENE_START && I32(O_MODE) == 3) {
            /* CONTINUE was picked: it's PRACTICE now, so open the menu instead */
            I32(O_SCENE) = SCENE_MENU;
            I32(O_MODE) = modeBefore;
            menuOpen();
            menuDraw();
            U32(O_SPRITES) = 0;
            return 0;
        }
        titleItems();
    }

    /* ---- after the tick ---- */
    if (startedThisFrame && g_practiceRun && scene == SCENE_INGAME) {
        I16(O_LIVES) = (int16_t)cfg.lives;
        setPower(cfg.power);
        I16(O_BOMBS) = (int16_t)cfg.bombs;
        I16(O_SHIELD) = (int16_t)cfg.shield;
        fnHudStock(g_inst);
        if (cfg.autoSave && g_runPoint.kind == PT_START) { g_pendingAutoSave = 1; g_autoSavedThisRun = 1; }
        logf_("practice run: stage %x point kind %d part %d", I32(O_STAGE), g_runPoint.kind, g_runPoint.part);
    }
    /* locked power: undo what a P item (+1), a respawn (back to 0) or a loaded state did to it */
    if (cfg.lockPower && g_practiceRun && inRunMode() && scene == SCENE_INGAME && I16(O_POWER) != cfg.power) {
        logf_("power %d -> locked %d", I16(O_POWER), cfg.power);
        setPower(cfg.power);
    }
    if (loadedThisFrame) redrawTextAfterLoad();

    if (scene == SCENE_INGAME && inRunMode()) {
        int st = I32(O_STAGE) & 0xf;
        /* the stage intro ("STAGE n") just finished: jump to the chosen section */
        if (g_jumpPending && !loadedThisFrame && ssBefore == 0x100 && I16(O_STAGE_STATE) != 0x100) {
            const Point *p = &g_runPoint;
            g_jumpPending = 0;
            if (p->sec >= 0 && kSec[p->sec].stage == st) {
                /* exact: recorded script state/timer, background scroll state and tile cache */
                const SecInfo *r = &kSec[p->sec];
                I16(O_STAGE_STATE) = (int16_t)r->state;
                I16(O_STAGE_TIMER) = r->timer;
                memcpy(g_inst + SEC_BG_START, kSecBg[p->sec], SEC_BG_LEN);
                I32(0x44c8bcu) = r->x44c8bc;
                bgRedrawFromCache();
                if (p->kind == PT_TRUE) fnStopBgm(g_inst + O_AUDIO);   /* its own music starts right away */
                if (cfg.autoSave && p->kind != PT_BOSS) { g_pendingAutoSave = 1; g_autoSavedThisRun = 1; }
            } else if (p->kind == PT_MIDBOSS && kMid[st].state) {
                I16(O_STAGE_STATE) = kMid[st].state;
                I16(O_STAGE_TIMER) = 0;
                U32(O_BG_LOOPSTART) = kMid[st].loopStart;
                U32(O_BG_LOOPSTART + 4) = kMid[st].loopEnd;
                if (cfg.bossBg) bgTeleportToLoop();
                if (cfg.autoSave) { g_pendingAutoSave = 1; g_autoSavedThisRun = 1; }
            } else {
                I16(O_STAGE_STATE) = 0x200;
                I16(O_STAGE_TIMER) = 0;
                g_bgTeleportArmed = cfg.bossBg;
            }
            logf_("jumped: stage %x -> state %x timer %d", I32(O_STAGE), I16(O_STAGE_STATE), I16(O_STAGE_TIMER));
        }
        /* boss jump: the boss section sets its background loop on its first frame; move the
         * background there so it doesn't scroll through the whole stage during the fight */
        if (g_bgTeleportArmed && I16(O_STAGE_STATE) == 0x200 && I16(O_STAGE_TIMER) == 1) {
            g_bgTeleportArmed = 0;
            bgTeleportToLoop();
        }
        /* boss: auto-save once the boss music kicks in */
        uint32_t bgm = U32(O_BGM);
        if (g_practiceRun && cfg.autoSave && g_runPoint.kind == PT_BOSS && !g_autoSavedThisRun && !loadedThisFrame &&
            I16(O_STAGE_STATE) == 0x200 && bgm != g_prevBgm && bgm >= 0x20 && bgm <= 0x27) {
            g_pendingAutoSave = 1;
            g_autoSavedThisRun = 1;
        }
    }
    g_prevBgm = U32(O_BGM);

    /* reload on hit: a death starts (death counter 0 -> non-zero), or the shield took a hit.
     * Only to a state saved (or loaded) in this run, never to one left over from another. */
    if (cfg.reload && g_practiceRun && g_slot.valid && g_slotRun == g_runId && !loadedThisFrame && !startedThisFrame &&
        g_reloadCountdown == 0 && scene == SCENE_INGAME && inRunMode()) {
        int died = deadBefore == 0 && I16(O_DEAD) != 0;
        int shieldHit = cfg.reload == 1 && shieldBefore > 0 && I16(O_SHIELD) < shieldBefore;
        if (died || shieldHit) {
            g_reloadCountdown = cfg.reloadDelay;
            logf_("hit (%s), reloading in %d frames", died ? "death" : "shield", cfg.reloadDelay);
        }
    }

    /* debug: record every stage-script section change (used to build the section table) */
    if (cfg.record && scene == SCENE_INGAME && inRunMode()) {
        static int recStage = -1, recSS = -1, recFrames = 0;
        int stg = I32(O_STAGE), ss = I16(O_STAGE_STATE);
        if (stg != recStage) { recStage = stg; recFrames = 0; recSS = -1; }
        recFrames++;
        if (ss != recSS) {
            recSS = ss;
            char path[MAX_PATH + 32];
            snprintf(path, sizeof path, "%s\\crs68k_sections.txt", g_dir);
            HANDLE h = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                static char line[4096];
                int n = snprintf(line, sizeof line, "stage=%x state=%x frame=%d timer=%d x44c8bc=%d bg=",
                                 stg, ss, recFrames, I16(O_STAGE_TIMER), I32(0x44c8bc));
                for (uint32_t o = 0x30f3dc; o < 0x30f630 && n < (int)sizeof line - 4; o++)
                    n += snprintf(line + n, sizeof line - n, "%02x", U8(o));
                line[n++] = '\r'; line[n++] = '\n';
                DWORD w; WriteFile(h, line, (DWORD)n, &w, NULL); CloseHandle(h);
            }
        }
    }

    applySpeed(inRunMode() && (scene == SCENE_INGAME || scene == SCENE_GAMEOVER) ? g_speed : 100);

    /* practice / loaded runs don't write replays or hi-scores: skip straight back to the title */
    if (g_tainted && inRunMode() && scene >= 0xb && scene <= 0xe) {
        I32(O_SCENE) = SCENE_TO_TITLE;
        I32(O_SCENE_TIMER) = -1;
        scene = SCENE_TO_TITLE;
    }

    /* a run just ended (scene 15 -> title). Clear the debug flags so the attract demo plays
     * normally, and if the run was a practice / loaded one, put the stock demo back: the
     * demo replays the last run's inputs, which can't reproduce a modified run. */
    if (sceneBefore == SCENE_TO_TITLE && scene == 1) {
        /* the game puts the cursor on its CONTINUE; leave it on what was just played */
        if (modeBefore >= 2 && modeBefore <= 4) I32(O_TITLE_ITEM) = g_practiceRun ? 1 : 0;
        I32(O_BOSS_ONLY) = 0;
        I32(O_MUTEKI) = 0;
        if (g_tainted) {
            int r = (int)fnLoadDemo(g_inst + O_STREAMS, 0);
            logf_("run ended, stock demo restored (%d)", r);
        }
        g_tainted = 0;
        g_practiceRun = 0;
        g_jumpPending = 0;
        g_skipIntro = g_gotoLabel = g_pmOpen = 0;
        g_bgTeleportArmed = 0;
        g_reloadCountdown = 0;
    }

    /* practice leaves the game's own CONTINUE stage alone */
    if (scene == SCENE_MENU && g_contKeep) { I32(O_CONT_STAGE) = g_contStage; g_contKeep = 0; }

    /* ---- text overlay ---- */
    if (scene == SCENE_INGAME && inRunMode() && g_tainted) {
        if (I32(O_PAUSED)) pauseDraw();
        else if (g_pauseRows) pauseErase();
    }
    if (scene == SCENE_MENU) {
        char t[40];
        if (cfg.kFire) snprintf(t, sizeof t, "%s AUTO-FIRE: %s", keyName(cfg.kFire), cfg.autoFire ? "ON" : "OFF");
        else           snprintf(t, sizeof t, "AUTO-FIRE: %s", cfg.autoFire ? "ON" : "OFF");
        textRow(30, t);
        g_msgTimer = 0; g_msgPending = 0;
    } else {
        if (live && g_msgPending && (scene == SCENE_INGAME || scene == SCENE_GAMEOVER)) {
            g_msgPending = 0;
            blankRow30(30);
            fnText(g_inst, 1, 30, g_msg);
        }
        if (live && g_msgTimer > 0 && --g_msgTimer == 0 && (scene == SCENE_INGAME || scene == SCENE_GAMEOVER))
            blankRow30(g_msgLen);
    }
    return ret;
}

int64_t hookLogic(uint8_t *inst)
{
    if (!g_inited) {
        g_inited = 1;
        buildPoints();
        loadConfig();
        logf_("hook active, instance %p", inst);
    }
    if (inst != g_inst) return fnLogic(inst);   /* never expected */

    int64_t ret = tick(inst, 1);
    if (ret != 0 || !g_skipIntro) return ret;

    /* The section was changed: run the stage intro in one go, with hands off, up to the jump. */
    int32_t buttons[8], held[8];
    memcpy(buttons, g_inst + O_BUTTONS, sizeof buttons);
    memcpy(held, g_inst + O_IN_UP, sizeof held);
    memset(g_inst + O_BUTTONS, 0, sizeof buttons);
    memset(g_inst + O_IN_UP, 0, sizeof held);
    for (int i = 0; i < 1200 && ret == 0 && g_jumpPending && I32(O_SCENE) == SCENE_INGAME; i++) {
        U32(O_SPRITES) = 0;                     /* only the last tick's are for the screen */
        ret = tick(inst, 0);
    }
    memcpy(g_inst + O_BUTTONS, buttons, sizeof buttons);
    memcpy(g_inst + O_IN_UP, held, sizeof held);
    g_skipIntro = 0;
    if (!g_pendingAutoSave) showSection();      /* a boss: its state is saved later on */
    return ret;
}

/* ------------------------------------------------------------------------- */
/* Installation                                                               */
/* ------------------------------------------------------------------------- */
static void *allocNear(uint8_t *target)
{
    SYSTEM_INFO si; GetSystemInfo(&si);
    uintptr_t gran = si.dwAllocationGranularity;
    uintptr_t start = (uintptr_t)target & ~(gran - 1);
    for (uintptr_t d = gran; d < 0x70000000u; d += gran) {
        if (start > d) {
            void *p = VirtualAlloc((void *)(start - d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
            if (p) return p;
        }
        void *p = VirtualAlloc((void *)(start + d), 4096, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
        if (p) return p;
    }
    return NULL;
}

static int patchCode(uint8_t *at, const void *bytes, size_t n)
{
    DWORD old;
    if (!VirtualProtect(at, n, PAGE_EXECUTE_READWRITE, &old)) { snprintf(g_installError, sizeof g_installError, "VirtualProtect failed."); return 0; }
    memcpy(at, bytes, n);
    VirtualProtect(at, n, old, &old);
    FlushInstructionCache(GetCurrentProcess(), at, n);
    return 1;
}

/* point one of the game's calls at a function of ours, by way of a jump that's near enough */
static int hookCall(uint8_t *site, uint8_t *stub, void *target)
{
    intptr_t dist = stub - (site + 5);
    if (dist > INT32_MAX || dist < INT32_MIN) { snprintf(g_installError, sizeof g_installError, "Trampoline out of range."); return 0; }
    stub[0] = 0xFF; stub[1] = 0x25; stub[2] = stub[3] = stub[4] = stub[5] = 0;   /* jmp [rip+0] */
    memcpy(stub + 6, &target, 8);
    FlushInstructionCache(GetCurrentProcess(), stub, 14);
    int32_t rel = (int32_t)dist;
    return patchCode(site + 1, &rel, 4);
}

static int isCallTo(uint32_t site, uint32_t target)
{
    int32_t rel; memcpy(&rel, g_base + site + 1, 4);
    return g_base[site] == 0xE8 && g_base + site + 5 + rel == g_base + target;
}

static int install(void)
{
    g_base = (uint8_t *)GetModuleHandleA(NULL);
    IMAGE_DOS_HEADER *dos = (IMAGE_DOS_HEADER *)g_base;
    IMAGE_NT_HEADERS64 *nt = (IMAGE_NT_HEADERS64 *)(g_base + dos->e_lfanew);
    if (nt->FileHeader.TimeDateStamp != EXPECT_TIMESTAMP || nt->OptionalHeader.SizeOfImage != EXPECT_IMAGESIZE) {
        snprintf(g_installError, sizeof g_installError,
                 "This exe isn't Cho Ren Sha 68k ver1.10 build 2025/06/15 WIP19 (timestamp %08lx).",
                 (unsigned long)nt->FileHeader.TimeDateStamp);
        return 0;
    }
    for (size_t i = 0; i < sizeof kSigs / sizeof kSigs[0]; i++)
        if (memcmp(g_base + kSigs[i].rva, kSigs[i].bytes, 8) != 0) {
            snprintf(g_installError, sizeof g_installError, "Code at RVA %05x doesn't match.", kSigs[i].rva);
            return 0;
        }
    if (!isCallTo(RVA_CALLSITE, RVA_LOGIC) || !isCallTo(RVA_POLLSITE, RVA_POLL)) {
        snprintf(g_installError, sizeof g_installError, "Hook site doesn't match.");
        return 0;
    }

    /* the speed setting is optional: without these exact bytes it's just not there */
    g_speedOk = memcmp(g_base + RVA_SYNC_SITE, kSyncCode, 3) == 0 && g_base[RVA_SYNC_SITE + 3] == 0xe8;

    g_inst     = g_base + RVA_INSTANCE;
    fnLogic    = (FnLogic)(g_base + RVA_LOGIC);
    fnPoll     = (FnPoll)(g_base + RVA_POLL);
    fnSetPower = (FnInstInt)(g_base + RVA_SETPOWER);
    fnHudStock = (FnInst)(g_base + RVA_HUD_STOCK);
    fnHudScore = (FnInst)(g_base + RVA_HUD_SCORE);
    fnBgTile   = (FnBgTile)(g_base + RVA_BG_TILE);
    fnBgFull   = (FnInst)(g_base + RVA_BG_FULL);
    fnText     = (FnText)(g_base + RVA_TEXT);
    fnPlayBgm  = (FnPlayBgm)(g_base + RVA_PLAY_BGM);
    fnStopBgm  = (FnStopBgm)(g_base + RVA_STOP_BGM);
    fnLoadDemo = (FnLoadDemo)(g_base + RVA_LOAD_DEMO);
    fnPlaySe   = (FnPlaySe)(g_base + RVA_PLAY_SE);

    uint8_t *stub = (uint8_t *)allocNear(g_base + RVA_CALLSITE);
    if (!stub) { snprintf(g_installError, sizeof g_installError, "Couldn't allocate a trampoline."); return 0; }
    if (!hookCall(g_base + RVA_POLLSITE, stub + 16, (void *)hookPoll)) return 0;    /* does nothing until hookLogic has run */
    if (!hookCall(g_base + RVA_CALLSITE, stub, (void *)hookLogic)) return 0;
    uint8_t se = SE_OK & 0xff;                                  /* PRACTICE opens a menu: the menu sound, not the start one */
    patchCode(g_base + RVA_CONT_SE + 1, &se, 1);
    return 1;
}

/* ------------------------------------------------------------------------- */
/* dinput8 proxy                                                              */
/* ------------------------------------------------------------------------- */
static HMODULE g_real;
static FARPROC realProc(const char *name)
{
    if (!g_real) {
        char p[MAX_PATH];
        UINT n = GetSystemDirectoryA(p, MAX_PATH);
        if (n == 0 || n > MAX_PATH - 16) return NULL;
        strcat(p, "\\dinput8.dll");
        g_real = LoadLibraryA(p);
        if (!g_real) return NULL;
    }
    return GetProcAddress(g_real, name);
}

static int g_reported;
static void reportOnce(void)
{
    if (g_reported) return;
    g_reported = 1;
    if (g_hookInstalled) { logf_("crs68k practice tool: hook installed"); return; }
    logf_("crs68k practice tool NOT active: %s", g_installError);
    char m[512];
    snprintf(m, sizeof m, "CRS68K practice tool is not active:\n%s\n\nThe game will run normally.", g_installError);
    MessageBoxA(NULL, m, "crs68k_practice (dinput8.dll)", MB_OK | MB_ICONWARNING);
}

__declspec(dllexport) HRESULT WINAPI DirectInput8Create(HINSTANCE h, DWORD v, REFIID r, LPVOID *o, void *u)
{
    reportOnce();
    typedef HRESULT (WINAPI *Fn)(HINSTANCE, DWORD, REFIID, LPVOID *, void *);
    Fn f = (Fn)realProc("DirectInput8Create");
    return f ? f(h, v, r, o, u) : E_FAIL;
}
__declspec(dllexport) HRESULT WINAPI DllCanUnloadNow(void)
{ typedef HRESULT (WINAPI *Fn)(void); Fn f = (Fn)realProc("DllCanUnloadNow"); return f ? f() : S_FALSE; }
__declspec(dllexport) HRESULT WINAPI DllGetClassObject(REFCLSID c, REFIID r, LPVOID *o)
{ typedef HRESULT (WINAPI *Fn)(REFCLSID, REFIID, LPVOID *); Fn f = (Fn)realProc("DllGetClassObject"); return f ? f(c, r, o) : E_FAIL; }
__declspec(dllexport) HRESULT WINAPI DllRegisterServer(void)
{ typedef HRESULT (WINAPI *Fn)(void); Fn f = (Fn)realProc("DllRegisterServer"); return f ? f() : E_FAIL; }
__declspec(dllexport) HRESULT WINAPI DllUnregisterServer(void)
{ typedef HRESULT (WINAPI *Fn)(void); Fn f = (Fn)realProc("DllUnregisterServer"); return f ? f() : E_FAIL; }
__declspec(dllexport) LPCVOID WINAPI GetdfDIJoystick(void)
{ typedef LPCVOID (WINAPI *Fn)(void); Fn f = (Fn)realProc("GetdfDIJoystick"); return f ? f() : NULL; }

BOOL WINAPI DllMain(HINSTANCE hinst, DWORD reason, LPVOID reserved)
{
    (void)reserved;
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(hinst);
        DWORD n = GetModuleFileNameA(NULL, g_dir, MAX_PATH);
        if (n && n < MAX_PATH) { char *s = strrchr(g_dir, '\\'); if (s) *s = 0; }
        g_hookInstalled = install();
    }
    return TRUE;
}
