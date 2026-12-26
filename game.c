/*
 * MINI GTA: POLICE CHASE  (Windows Console, C)
 *
 * Compile (MinGW / gcc):   gcc minigta.c -o minigta.exe
 * Compile (MSVC):          cl minigta.c
 * Code::Blocks / Dev-C++:  File အသစ်ဖွင့်ပြီး Build & Run နှိပ်ပါ
 *
 * Console window ကို 80 x 30 အဖြစ် program က အလိုလို ချိန်ပေးပါတယ်။
 *
 * Controls:
 *   UP    = Gas          DOWN  = Brake
 *   LEFT / RIGHT = Steer (ကား ရွေ့နေမှ ကွေ့လို့ရ)
 *   SPACE = Nitro        ESC   = Menu သို့ ပြန်
 *   M     = Sound effect ON/OFF (ကားတိုက်၊ ကြယ်ကောက် စတာတွေမှာပဲ အသံထွက်)
 */

#define _CRT_SECURE_NO_WARNINGS
#include <stdio.h>
#include <stdlib.h>
#include <time.h>
#include <windows.h>

/* ---------------- Settings ---------------- */
#define SCR_W 80
#define SCR_H 30

#define NUM_LANES   5                   /* လမ်းကြော ၅ ကြော */
#define ROAD_LEFT   18
#define ROAD_RIGHT  66
#define ROAD_MID    ((ROAD_LEFT + ROAD_RIGHT) / 2)   /* = 42 */
#define ROAD_TOP    5
#define ROAD_BOTTOM 28
#define PLAYER_Y    22                  /* ရှေ့ကို ၁၇ ကြောင်း မြင်ရ */

#define MAX_TRAFFIC 8
#define MAX_MONEY   5

#define FRAME_MS 33
#define KEY(k) (GetAsyncKeyState(k) & 0x8000)

/* ---------------- Types ---------------- */
typedef enum { MENU, PLAYING, WIN, LOSE_TIME, LOSE_CRASH, QUIT } GameState;

typedef struct {
    int x, y;
    int speed;
    int health;
    int money;
} Player;

typedef struct {
    int   x;
    float y;
    int   speed;
    int   active;
    int   passed;
    int   type;     /* 0=Sedan 1=Truck 2=Taxi */
    WORD  color;
} Traffic;

typedef struct {
    int   x;
    float y;
    int   active;
    int   warn;     /* >0 = လမ်းထိပ်မှာ သတိပေးနေဆဲ (frame အရေအတွက်) */
    int   type;     /* 0 = coin $, 1 = star * */
} Money;

typedef struct {
    int   x;
    float gap;      /* player နောက်က အကွာအဝေး */
    int   active;
} Police;

typedef struct {
    int goalMoney;
    int timeLimit;
    int stars;       /* ကောက်ရမယ့် ကြယ်အရေအတွက် (0 = မလို) */
} Mission;

#define MAX_UPGRADE_LEVEL 3

typedef struct {
    int wallet;      /* စုထားတဲ့ ပိုက်ဆံ */
    int engine;      /* 0 ~ 3 */
    int armor;       /* 0 ~ 3 */
    int nitroTank;   /* 0 ~ 3 */
    int level;       /* လက်ရှိ Mission level (1, 2, 3 ...) */
} Garage;

/* ---------------- Screen buffer (flicker မရှိ) ---------------- */
static CHAR_INFO screen[SCR_W * SCR_H];
static const int lanes[NUM_LANES] = { 26, 34, 42, 50, 58 };

static void clearScreen(void) {
    int i;
    for (i = 0; i < SCR_W * SCR_H; i++) {
        screen[i].Char.AsciiChar = ' ';
        screen[i].Attributes = 7;
    }
}

static void putCh(int x, int y, char c, WORD color) {
    if (x < 0 || x >= SCR_W || y < 0 || y >= SCR_H) return;
    screen[y * SCR_W + x].Char.AsciiChar = c;
    screen[y * SCR_W + x].Attributes = color;
}

/* လမ်းအပိုင်းထဲမှာပဲ ဆွဲ (HUD ပေါ် မတက်အောင်) */
static void putRoadCh(int x, int y, char c, WORD color) {
    if (y < ROAD_TOP || y > ROAD_BOTTOM) return;
    putCh(x, y, c, color);
}

static void putText(int x, int y, const char *s, WORD color) {
    while (*s) putCh(x++, y, *s++, color);
}

/* Menu / Garage / Result screen တွေကို 80x30 ရဲ့ အလယ်မှာ ပြ (မူလ 60x25 layout အတိုင်း) */
#define UI_X ((SCR_W - 60) / 2)
#define UI_Y ((SCR_H - 25) / 2)
static void putTextUI(int x, int y, const char *s, WORD color) {
    putText(x + UI_X, y + UI_Y, s, color);
}

static void present(void) {
    COORD size = { SCR_W, SCR_H }, zero = { 0, 0 };
    SMALL_RECT area = { 0, 0, SCR_W - 1, SCR_H - 1 };
    WriteConsoleOutputA(GetStdHandle(STD_OUTPUT_HANDLE),
                        screen, size, zero, &area);
}

static void hideCursor(void) {
    CONSOLE_CURSOR_INFO info;
    info.dwSize = 1;
    info.bVisible = FALSE;
    SetConsoleCursorInfo(GetStdHandle(STD_OUTPUT_HANDLE), &info);
}

/* ---------------- Sound effects (Beep() သုံး၊ ဖိုင်မလို၊ link flag မလို) ----------------
 * ဂီတ မပါပါ။ အဖြစ်အပျက်ဖြစ်မှသာ (ကားတိုက်၊ ကြယ်/ပိုက်ဆံကောက်၊ Mission ပြီး၊ Garage ဝယ်)
 * တိုတိုလေး အသံထွက်မယ်။ Beep() က ခဏစောင့်ရတာမို့ သီးသန့် thread က တီးပေးတယ်၊
 * ဒါကြောင့် ဂိမ်း မနှေးဘူး။
 */
enum { SFX_NONE, SFX_COIN, SFX_STAR, SFX_CRASH, SFX_BUY, SFX_DENY, SFX_WIN, SFX_LOSE };

static volatile int g_soundOn   = 1;
static volatile int g_sfx       = SFX_NONE;

static void doSfx(int id) {
    switch (id) {
    case SFX_COIN:  Beep(988, 50);  Beep(1319, 80); break;
    case SFX_STAR:  Beep(784, 50);  Beep(988, 50);  Beep(1175, 50); Beep(1568, 110); break;
    case SFX_CRASH: Beep(180, 70);  Beep(120, 90);  Beep(70, 140);  break;
    case SFX_BUY:   Beep(880, 60);  Beep(1175, 100); break;
    case SFX_DENY:  Beep(200, 130); break;
    case SFX_WIN:   Beep(523, 130); Beep(659, 130); Beep(784, 130); Beep(1047, 380); break;
    case SFX_LOSE:  Beep(392, 200); Beep(330, 200); Beep(262, 200); Beep(196, 420); break;
    default: break;
    }
}

static DWORD WINAPI audioThread(LPVOID arg) {
    int sfx;
    (void)arg;
    while (1) {
        sfx = g_sfx;
        if (sfx != SFX_NONE) {
            g_sfx = SFX_NONE;
            if (g_soundOn) doSfx(sfx);
        } else {
            Sleep(10);
        }
    }
    return 0;
}

static void soundInit(void) {
    HANDLE h = CreateThread(NULL, 0, audioThread, NULL, 0, NULL);
    if (h) CloseHandle(h);
}

static void playSfx(int id) { g_sfx = id; }

/* M key နဲ့ Sound ON/OFF (key တစ်ခါနှိပ်ရင် တစ်ခါပဲ ပြောင်း) */
static void checkSoundKey(void) {
    static int prev = 0;
    int now = KEY('M') ? 1 : 0;
    if (now && !prev) g_soundOn = !g_soundOn;
    prev = now;
}

/* ---------------- Drawing ---------------- */
/* ---------------- Roadside trees (5 ကျယ် x 3 မြင့်) ---------------- */
static const char *TREE_PINE[3]  = { " /^\\ ", "/^^^\\", "  |  " };
static const char *TREE_ROUND[3] = { " ,@, ", "(@@@)", "  |  " };

static void drawTreeRow(int cx, int y, int row,
                        const char *const spr[3], WORD leaf) {
    int c;
    for (c = 0; c < 5; c++) {
        char ch = spr[row][c];
        if (ch == ' ') continue;
        putCh(cx - 2 + c, y, ch, (ch == '|') ? 6 : leaf);   /* ပင်စည် = အညို */
    }
}

static void drawRoad(int offset) {
    int y, k, d;
    for (y = ROAD_TOP; y <= ROAD_BOTTOM; y++) {
        putCh(ROAD_LEFT,  y, '|', 15);
        putCh(ROAD_RIGHT, y, '|', 15);

        /* လမ်းကြောခြားတဲ့ မျဉ်းပြတ် (လမ်းနဲ့အတူ ရွေ့) */
        if (((y - offset) % 6 + 6) % 6 < 2) {
            for (d = 0; d < NUM_LANES - 1; d++)
                putCh(lanes[d] + 4, y, ':', 8);
        }

        /* ဘယ်ဘက် - သစ်ထင်းရှူးပင် (၁၂ ကြောင်းတစ်ပင်) */
        k = ((y - offset) % 12 + 12) % 12;
        if (k < 3) drawTreeRow(10, y, k, TREE_PINE, 10);

        /* ညာဘက် - အဝိုင်းပင် (၁၃ ကြောင်းတစ်ပင်၊ အချိန်ကွာ) */
        k = ((y - offset + 6) % 13 + 13) % 13;
        if (k < 3) drawTreeRow(74, y, k, TREE_ROUND, 2);
    }
}

/* ---------------- Car sprites (5 ကျယ် x 4 မြင့်၊ အပေါ်ဘက် = ရှေ့) ----------------
 *  #  = ဘီး (မီးခိုးရောင်)      =  = မှန် (အပြာဖျော့)
 *  o  = ရှေ့မီး (ဝါ)           !  = နောက်မီး (အနီ)
 *  L/R = ရဲကား siren (အနီ/အပြာ ပြောင်းလှည့်)
 *  space = ဖောက်ထွင်း (လမ်း ပြန်မြင်ရ)
 */
static const char *SPR_PLAYER[4] = { "o/^\\o", "#|=|#", "#|_|#", "!---!" };
static const char *SPR_SEDAN[4]  = { "o---o", "#|=|#", "#|-|#", "!___!" };
static const char *SPR_TRUCK[4]  = { "o[=]o", "#|||#", "#|||#", "!###!" };
static const char *SPR_TAXI[4]   = { "o---o", "#|=|#", "#|T|#", "!___!" };
static const char *SPR_POLICE[4] = { "o/=\\o", "#LPR#", "#|_|#", "!---!" };

/* x = ကားအလယ်၊ y = ကားအောက်ဆုံးအတန်း */
static void drawSprite(int x, int y, const char *const rows[4],
                       WORD body, int frame) {
    int r, c;
    WORD sirenA = ((frame / 5) % 2) ? 12 : 9;
    WORD sirenB = ((frame / 5) % 2) ? 9 : 12;

    for (r = 0; r < 4; r++) {
        for (c = 0; c < 5; c++) {
            char ch = rows[r][c];
            WORD col = body;

            if (ch == ' ') continue;
            switch (ch) {
            case '#': col = 8;  break;
            case '=': col = 11; break;
            case 'o': col = 14; break;
            case '!': col = 12; break;
            case 'L': col = sirenA; ch = '@'; break;
            case 'R': col = sirenB; ch = '@'; break;
            default: break;
            }
            if (body == 7) col = 7;      /* ထိထားချိန် အဖြူမှိတ် */
            putRoadCh(x - 2 + c, y - 3 + r, ch, col);
        }
    }
}

static void drawTraffic(const Traffic *t, int frame) {
    const char *const *spr = (t->type == 1) ? SPR_TRUCK :
                             (t->type == 2) ? SPR_TAXI  : SPR_SEDAN;
    drawSprite(t->x, (int)t->y, spr, t->color, frame);
}

#define HUD_X     ROAD_LEFT          /* HUD ဘယ်ဘက်စ */
#define HUD_RIGHT (ROAD_LEFT + 26)   /* HUD ညာဘက်ကော်လံ */
#define STATUS_X  (ROAD_LEFT + 32)   /* သတိပေးစာ နေရာ (လမ်းမပေါ် မဟုတ်) */

static void drawHUD(const Player *p, int timeLeft, int nitroPct,
                    const Mission *m, int shakeX,
                    int topSpeed, int maxHealth, int level, int stars) {
    char buf[64];
    int sx = shakeX;

    putText(HUD_X + sx, 0, "MINI GTA: POLICE CHASE", 14);
    sprintf(buf, "LV.%d GOAL: $%d", level, m->goalMoney);
    putText(HUD_RIGHT + sx, 0, buf, 11);

    sprintf(buf, "SPEED: %3d/%d km/h", p->speed, topSpeed);
    putText(HUD_X + sx, 1, buf, 14);

    if (m->stars > 0) {
        sprintf(buf, "STARS: %d/%d", stars, m->stars);
        putText(HUD_RIGHT + sx, 1, buf, stars >= m->stars ? 10 : 14);
    }

    sprintf(buf, "HEALTH: %d/%d    MONEY: $%d", p->health, maxHealth, p->money);
    putText(HUD_X + sx, 2, buf, p->health <= 1 ? 12 : 14);

    sprintf(buf, "TIME: %02d:%02d    NITRO: %3d%%",
            timeLeft / 60, timeLeft % 60, nitroPct);
    putText(HUD_X + sx, 3, buf, 14);

    putText(HUD_X, 4, "UP:Gas DOWN:Brake L/R:Steer SPACE:Nitro M:Sound ESC:Menu", 8);
}

/* ---------------- Police ---------------- */
static void updatePolice(Police *p, Player *pl, int *hitCooldown,
                         int frame, int policeSpeed) {
    if (!p->active) return;

    /* player က police ထက်မြန်ရင် ကွာ၊ နှေးရင် ကပ် */
    p->gap += (pl->speed - policeSpeed) * 0.0015f;
    if (p->gap > 20.0f) p->gap = 20.0f;

    /* Player ရှိရာ လိုက် (၃ frame တစ်ခါ ၁ လှမ်း) */
    if (frame % 3 == 0) {
        if (p->x < pl->x) p->x++;
        else if (p->x > pl->x) p->x--;
    }

    /* ကပ်မိရင် ရိုက် (ram) */
    if (p->gap <= 3.0f && abs(p->x - pl->x) <= 3) {
        if (*hitCooldown == 0) {
            pl->health--;
            pl->speed /= 2;
            *hitCooldown = 30;
            p->gap = 9.0f;
        }
    }
}

static void drawPolice(const Police *p, const Player *pl, int frame) {
    int py = pl->y + (int)p->gap;
    if (!p->active) return;
    if (py - 3 > ROAD_BOTTOM) return;        /* screen အပြင်ဆို မပြ */
    drawSprite(p->x, py, SPR_POLICE, 15, frame);
}

/* ---------------- Spawning ---------------- */
static void spawnTraffic(Traffic t[]) {
    int i, j, lane;
    for (i = 0; i < MAX_TRAFFIC; i++) {
        if (t[i].active) continue;

        lane = lanes[rand() % NUM_LANES];
        for (j = 0; j < MAX_TRAFFIC; j++) {      /* လမ်းကြောတူ ထပ်မနေအောင် */
            if (t[j].active && t[j].x == lane && t[j].y < ROAD_TOP + 9)
                return;
        }
        t[i].x      = lane;
        t[i].y      = (float)ROAD_TOP;
        t[i].speed  = 40 + rand() % 60;
        t[i].active = 1;
        t[i].passed = 0;
        t[i].type   = rand() % 3;
        if (t[i].type == 1)      t[i].color = 15;     /* ထရပ်ကား အဖြူ */
        else if (t[i].type == 2) t[i].color = 14;     /* တက္ကစီ အဝါ */
        else {
            static const WORD sedanColors[4] = { 12, 13, 5, 3 };
            t[i].color = sedanColors[rand() % 4];
        }
        return;
    }
}

/* type 0 = ပိုက်ဆံ $၊ type 1 = ကြယ် * */
static void spawnItem(Money m[], int type) {
    int i;
    for (i = 0; i < MAX_MONEY; i++) {
        if (!m[i].active) {
            m[i].x = lanes[rand() % NUM_LANES];
            m[i].y = (float)ROAD_TOP;
            m[i].active = 1;
            m[i].type = type;
            m[i].warn = 40;          /* ~1.3 စက္ကန့် ကြိုသတိပေး */
            return;
        }
    }
}

/* ---------------- Score ---------------- */
static int calcScore(const Player *p, int timeLeft, int distance, int won) {
    int s = p->money + distance / 10;
    if (won) s += timeLeft * 10 + p->health * 100;
    return s;
}

/* ---------------- High score ---------------- */
static int loadHighScore(void) {
    int h = 0;
    FILE *f = fopen("highscore.txt", "r");
    if (f) {
        if (fscanf(f, "%d", &h) != 1) h = 0;
        fclose(f);
    }
    return h;
}

static void saveHighScore(int s) {
    FILE *f = fopen("highscore.txt", "w");
    if (f) { fprintf(f, "%d", s); fclose(f); }
}

/* ---------------- Garage ---------------- */
static void loadGarage(Garage *g) {
    FILE *f;
    int n;
    g->wallet = 0; g->engine = 0; g->armor = 0; g->nitroTank = 0; g->level = 1;

    f = fopen("garage.txt", "r");
    if (f) {
        n = fscanf(f, "%d %d %d %d %d",
                   &g->wallet, &g->engine, &g->armor, &g->nitroTank, &g->level);
        fclose(f);
        if (n < 4) {                 /* ဖိုင်ပျက်နေရင် အစကပြန် */
            g->wallet = 0; g->engine = 0; g->armor = 0; g->nitroTank = 0;
            g->level = 1;
        } else if (n == 4) {         /* level မပါတဲ့ ဖိုင်အဟောင်း */
            g->level = 1;
        }
    }
    /* ဖိုင်ကို လက်နဲ့ပြင်ထားရင်လည်း မကျော်အောင် ကန့်သတ် */
    if (g->wallet < 0) g->wallet = 0;
    if (g->level < 1) g->level = 1;
    if (g->engine    > MAX_UPGRADE_LEVEL) g->engine    = MAX_UPGRADE_LEVEL;
    if (g->armor     > MAX_UPGRADE_LEVEL) g->armor     = MAX_UPGRADE_LEVEL;
    if (g->nitroTank > MAX_UPGRADE_LEVEL) g->nitroTank = MAX_UPGRADE_LEVEL;
}

static void saveGarage(const Garage *g) {
    FILE *f = fopen("garage.txt", "w");
    if (f) {
        fprintf(f, "%d %d %d %d %d\n",
                g->wallet, g->engine, g->armor, g->nitroTank, g->level);
        fclose(f);
    }
}

/* Level ကနေ တကယ့် stat တွက် (Step 7.3 မှာ သုံးမယ်) */
static int maxSpeedOf(const Garage *g)  { return 200 + g->engine * 20; }
static int maxHealthOf(const Garage *g) { return 3 + g->armor; }
static int nitroMaxOf(const Garage *g)  { return 100 + g->nitroTank * 25; }
static int upgradeCost(int level)       { return 150 + level * 150; } /* 150, 300, 450 */

/* Level တစ်ခုချင်းစီရဲ့ Mission */
static Mission missionFor(int level) {
    Mission m;
    if (level <= 1) {                 /* Level 1: $500 / 1 မိနစ် */
        m.goalMoney = 500;  m.stars = 0;  m.timeLimit = 60;
    } else if (level == 2) {          /* Level 2: $1000 + ကြယ် ၃ ပွင့် / 2 မိနစ် */
        m.goalMoney = 1000; m.stars = 3;  m.timeLimit = 120;
    } else {                          /* Level 3+: တဖြည်းဖြည်း ခက်လာ */
        m.goalMoney = 1000 + (level - 2) * 500;
        m.stars     = 3 + (level - 2);
        if (m.stars > 5) m.stars = 5;
        m.timeLimit = 120 + (level - 2) * 15;
    }
    return m;
}

/* Mission အောင်ရင် Level တက်၊ ဝယ်ထားတဲ့ upgrade အားလုံး reset (Wallet မဖျက်) */
static void levelUp(Garage *g) {
    g->level++;
    g->engine = 0;
    g->armor = 0;
    g->nitroTank = 0;
}

/* ---------------- Main game ---------------- */
static GameState playGame(const Garage *garage, int *scoreOut, int *moneyOut) {
    Player  player;
    Traffic traffic[MAX_TRAFFIC];
    Money   money[MAX_MONEY];
    Police  police;
    Mission mission = missionFor(garage->level);

    DWORD startTime;
    GameState result = QUIT;

    int i, frame = 0;
    int offset = 0, roadAcc = 0;
    int hitCooldown = 0;
    int nitro = 100, nitroOn, up;
    int distance = 0;
    int trafficSpawn = 0, moneySpawn = 0, starSpawn = 100;
    int stars = 0, level = garage->level;
    int lastHealth;
    int msgTimer = 0;
    int elapsed, timeLeft = mission.timeLimit;
    int policeSpeed, policeCap, spawnInterval, shakeX;

    /* Garage upgrade တွေကို stat အဖြစ် ပြောင်း */
    int topSpeed  = maxSpeedOf(garage);      /* Engine    */
    int maxHealth = maxHealthOf(garage);     /* Armor     */
    int nitroMax  = nitroMaxOf(garage);      /* Nitro Tank */
    int nitroTop  = topSpeed + 100;          /* nitro သုံးရင် ကျော်နိုင်တဲ့ speed */

    player.x = ROAD_MID;
    player.y = PLAYER_Y;
    player.speed = 0;
    player.health = maxHealth;
    nitro = nitroMax;
    lastHealth = player.health;
    player.money = 0;

    for (i = 0; i < MAX_TRAFFIC; i++) traffic[i].active = 0;
    for (i = 0; i < MAX_MONEY; i++)   money[i].active = 0;

    police.x = ROAD_MID;
    police.gap = 14.0f;
    police.active = 1;

    startTime = GetTickCount();

    while (1) {
        frame++;

        /* ----- Timer ----- */
        elapsed  = (int)((GetTickCount() - startTime) / 1000);
        timeLeft = mission.timeLimit - elapsed;
        if (timeLeft <= 0) {
            timeLeft = 0;
            result = LOSE_TIME;
            break;
        }

        /* ----- Difficulty: အချိန်ကြာလေ ခက်လေ ----- */
        /* Level 1 = အရင်အတိုင်း။ Level 2+ = ပိုကြာတဲ့အတွက် ရဲ မြန်လာနှုန်း လျှော့၊ cap ထား */
        policeSpeed   = 120 + (level - 1) * 10 + elapsed * ((level == 1) ? 2 : 1);
        policeCap     = (level == 1) ? 240 : 185 + level * 15;
        if (policeSpeed > policeCap) policeSpeed = policeCap;
        spawnInterval = 35 - elapsed / 4;
        if (spawnInterval < 12) spawnInterval = 12;

        /* ----- 1. Input ----- */
        if (KEY(VK_ESCAPE)) { result = QUIT; break; }

        checkSoundKey();

        up = KEY(VK_UP) ? 1 : 0;
        nitroOn = (KEY(VK_SPACE) && nitro > 0 && player.speed > 0) ? 1 : 0;

        if (nitroOn) {
            player.speed += 8;
            if (player.speed > nitroTop) player.speed = nitroTop;
            nitro -= 2;
            if (nitro < 0) nitro = 0;
        } else {
            if (up && player.speed < topSpeed) {
                player.speed += 2;
                if (player.speed > topSpeed) player.speed = topSpeed;
            } else if (player.speed > topSpeed) {
                player.speed -= 4;                 /* nitro ပြီး ဖြည်းဖြည်းကျ */
            }
            if (!up && player.speed > 0 && player.speed <= topSpeed)
                player.speed--;                    /* friction */
            if (nitro < nitroMax && frame % 5 == 0) nitro++;
        }

        if (KEY(VK_DOWN)) {
            player.speed -= 3;
            if (player.speed < 0) player.speed = 0;
        }

        if (player.speed > 0 && frame % 2 == 0) {  /* ကားရွေ့မှ ကွေ့လို့ရ */
            if (KEY(VK_LEFT))  player.x--;
            if (KEY(VK_RIGHT)) player.x++;
        }

        /* ----- 2. Wall hit (Game Over မဟုတ်၊ damage + speed ကျ) ----- */
        if (player.x <= ROAD_LEFT + 2) {
            player.x = ROAD_LEFT + 3;
            player.speed = player.speed * 6 / 10;
            if (hitCooldown == 0) { player.health--; hitCooldown = 30; }
        }
        if (player.x >= ROAD_RIGHT - 2) {
            player.x = ROAD_RIGHT - 3;
            player.speed = player.speed * 6 / 10;
            if (hitCooldown == 0) { player.health--; hitCooldown = 30; }
        }

        /* ----- 3. Road scroll ----- */
        roadAcc += player.speed;
        while (roadAcc >= 150) { roadAcc -= 150; offset++; }
        distance += player.speed / 10;

        /* ----- 4. Spawn ----- */
        if (player.speed > 0) {
            if (++trafficSpawn >= spawnInterval) { trafficSpawn = 0; spawnTraffic(traffic); }
            if (++moneySpawn   >= 45)            { moneySpawn = 0;   spawnItem(money, 0); }
            /* ကြယ်: လိုအပ်တာ မပြည့်သေးမှ ၁၀ စက္ကန့်ခန့်တစ်ခါ ချပေး */
            if (mission.stars > 0 && stars < mission.stars && ++starSpawn >= 300) {
                starSpawn = 0;
                spawnItem(money, 1);
            }
        }

        if (hitCooldown > 0) hitCooldown--;
        if (msgTimer > 0) msgTimer--;

        /* ----- 5. Traffic update (ကိုယ်ပိုင် speed) ----- */
        for (i = 0; i < MAX_TRAFFIC; i++) {
            if (!traffic[i].active) continue;

            traffic[i].y += (player.speed - traffic[i].speed) * 0.01f;

            if (traffic[i].y > ROAD_BOTTOM + 2 || traffic[i].y < ROAD_TOP - 6) {
                traffic[i].active = 0;
                continue;
            }

            /* Near miss bonus */
            if (!traffic[i].passed && traffic[i].y > player.y + 4) {
                traffic[i].passed = 1;
                if (abs(player.x - traffic[i].x) >= 4 &&
                    abs(player.x - traffic[i].x) <= 5) {
                    player.money += 20;
                    msgTimer = 25;
                }
            }
        }

        /* ----- 6. Money update (မြေပေါ် ငြိမ်၊ လမ်းနဲ့အတူ ရွေ့) ----- */
        for (i = 0; i < MAX_MONEY; i++) {
            if (!money[i].active) continue;
            if (money[i].warn > 0) { money[i].warn--; continue; }   /* သတိပေးနေစဉ် မရွေ့သေး */
            money[i].y += player.speed * 0.01f;
            if (money[i].y > ROAD_BOTTOM + 1) money[i].active = 0;
        }

        /* ----- 7. Police ----- */
        updatePolice(&police, &player, &hitCooldown, frame, policeSpeed);

        /* ----- 8. Traffic collision ----- */
        for (i = 0; i < MAX_TRAFFIC; i++) {
            if (traffic[i].active &&
                abs(player.x - traffic[i].x) <= 3 &&
                abs(player.y - (int)traffic[i].y) <= 2) {

                if (hitCooldown == 0) {
                    player.health--;
                    player.speed /= 2;
                    hitCooldown = 30;
                    traffic[i].active = 0;
                }
                break;
            }
        }

        /* ----- 9. Collect money ----- */
        for (i = 0; i < MAX_MONEY; i++) {
            if (money[i].active &&
                abs(player.x - money[i].x) <= 2 &&
                (int)money[i].y >= player.y - 4 &&
                (int)money[i].y <= player.y + 1) {
                if (money[i].type == 1) { stars++; playSfx(SFX_STAR); }
                else { player.money += 100; playSfx(SFX_COIN); }
                money[i].active = 0;
            }
        }

        /* ----- Sound: ကားထိရင် (health လျော့ရင်) ----- */
        if (player.health < lastHealth) playSfx(SFX_CRASH);
        lastHealth = player.health;

        /* ----- 10. Win / Lose check ----- */
        if (player.health <= 0) { result = LOSE_CRASH; break; }
        if (player.money >= mission.goalMoney && stars >= mission.stars) { result = WIN; break; }

        /* ----- 11. Draw ----- */
        clearScreen();
        drawRoad(offset);

        for (i = 0; i < MAX_MONEY; i++) {
            if (money[i].active && money[i].warn == 0) {
                if (money[i].type == 1) {           /* ကြယ်  (*) */
                    putRoadCh(money[i].x - 1, (int)money[i].y, '(', 11);
                    putRoadCh(money[i].x,     (int)money[i].y, '*', 14);
                    putRoadCh(money[i].x + 1, (int)money[i].y, ')', 11);
                } else {
                    putRoadCh(money[i].x, (int)money[i].y, '$', 14);
                }
            }
        }
        for (i = 0; i < MAX_TRAFFIC; i++) {
            if (traffic[i].active)
                drawTraffic(&traffic[i], frame);
        }
        drawPolice(&police, &player, frame);

        /* Player (ထိထားရင် မှိတ်တုတ်မှိတ်တုတ်) */
        drawSprite(player.x, player.y, SPR_PLAYER,
                   (hitCooldown > 0 && (frame / 3) % 2) ? 7 : 10, frame);

        /* Nitro မီးလျှံ */
        if (nitroOn) {
            putRoadCh(player.x,     player.y + 1, '*', 14);
            putRoadCh(player.x - 1, player.y + 2, '*', 12);
            putRoadCh(player.x + 1, player.y + 2, '*', 12);
        }

        /* Screen shake (ထိတဲ့အခါ HUD တုန်) */
        shakeX = (hitCooldown > 22) ? ((frame % 2) ? 1 : -1) : 0;
        /* ပိုက်ဆံ ကြိုသတိပေး (ကားတွေအပေါ်မှာ ထပ်မြင်ရအောင် နောက်ဆုံးဆွဲ) */
        for (i = 0; i < MAX_MONEY; i++) {
            if (money[i].active && money[i].warn > 0) {
                /* နောက်ဆုံး ၁၂ frame = အစိမ်း၊ မီးမှိတ်မှာမဟုတ်ဘဲ တည်ငြိမ် */
                if (money[i].warn < 12 || (frame / 3) % 2) {
                    WORD wc = (money[i].warn < 12) ? 10 : (money[i].type == 1 ? 11 : 14);
                    char sym = (money[i].type == 1) ? '*' : '$';
                    putRoadCh(money[i].x - 1, ROAD_TOP,     'v', wc);
                    putRoadCh(money[i].x,     ROAD_TOP,     sym, wc);
                    putRoadCh(money[i].x + 1, ROAD_TOP,     'v', wc);
                    putRoadCh(money[i].x,     ROAD_TOP + 1, 'v', wc);
                }
            }
        }

        drawHUD(&player, timeLeft, nitro * 100 / nitroMax, &mission, shakeX,
                topSpeed, maxHealth, level, stars);

        /* သတိပေးစာတွေကို လမ်းပေါ်မှာ မဟုတ်ဘဲ အပေါ်ဆုံး HUD ဘက်မှာပဲ ပြ */
        if (police.gap < 12.0f && (frame / 4) % 2)
            putText(STATUS_X, 2, "!! POLICE CLOSE !!", 12);

        if (player.money >= mission.goalMoney && stars < mission.stars) {
            if ((frame / 5) % 2)
                putText(STATUS_X, 3, "MONEY OK! COLLECT STARS (*)", 14);
        } else if (msgTimer > 0) {
            putText(STATUS_X, 3, "NEAR MISS! +$20", 11);
        }

        present();
        Sleep(FRAME_MS);
    }

    if (result == WIN) playSfx(SFX_WIN);
    else if (result != QUIT) playSfx(SFX_LOSE);

    *scoreOut = calcScore(&player, timeLeft, distance, result == WIN);
    *moneyOut = player.money;
    return result;
}

/* ---------------- Menu ---------------- */
/* ---------------- Garage (Step 7.2) ---------------- */
static const char *UPG_NAME[3] = { "ENGINE", "ARMOR", "NITRO TANK" };
static const char *UPG_STAT[3] = { "Max speed", "Max health", "Nitro capacity" };

static int getLevel(const Garage *g, int i) {
    return (i == 0) ? g->engine : (i == 1) ? g->armor : g->nitroTank;
}

static void addLevel(Garage *g, int i) {
    if (i == 0) g->engine++;
    else if (i == 1) g->armor++;
    else g->nitroTank++;
}

static int statOf(const Garage *g, int i) {
    return (i == 0) ? maxSpeedOf(g) : (i == 1) ? maxHealthOf(g) : nitroMaxOf(g);
}

static void showGarage(Garage *g) {
    int sel = 0, msgTimer = 0, msgOk = 0;
    int i, k, lvl, r, cost;
    char buf[80], bar[MAX_UPGRADE_LEVEL + 1];
    Garage next;

    while (KEY(VK_RETURN)) Sleep(10);      /* Menu က ENTER ကို မဝင်အောင် */
    Sleep(100);

    while (1) {
        clearScreen();
        checkSoundKey();
        sprintf(buf, "=== GARAGE ===   MISSION LEVEL %d", g->level);
        putTextUI(12, 3, buf, 14);
        sprintf(buf, "WALLET: $%d", g->wallet);
        putTextUI(10, 5, buf, 10);

        for (i = 0; i < 3; i++) {
            r = 8 + i * 3;
            lvl = getLevel(g, i);

            for (k = 0; k < MAX_UPGRADE_LEVEL; k++)
                bar[k] = (k < lvl) ? '#' : '-';
            bar[MAX_UPGRADE_LEVEL] = '\0';

            sprintf(buf, "%s%-11s Lv %d/%d  [%s]",
                    sel == i ? "> " : "  ", UPG_NAME[i],
                    lvl, MAX_UPGRADE_LEVEL, bar);
            putTextUI(8, r, buf, sel == i ? 10 : 7);

            if (lvl >= MAX_UPGRADE_LEVEL) {
                sprintf(buf, "%s: %d  (MAX LEVEL)", UPG_STAT[i], statOf(g, i));
                putTextUI(12, r + 1, buf, 11);
            } else {
                cost = upgradeCost(lvl);
                next = *g;
                addLevel(&next, i);
                sprintf(buf, "%s: %d -> %d   Cost $%d",
                        UPG_STAT[i], statOf(g, i), statOf(&next, i), cost);
                putTextUI(12, r + 1, buf, g->wallet >= cost ? 14 : 8);
            }
        }

        putTextUI(8, 17, sel == 3 ? "> BACK" : "  BACK", sel == 3 ? 10 : 7);

        if (msgTimer > 0) {
            msgTimer--;
            putTextUI(8, 20, msgOk ? "UPGRADED!" : "NOT ENOUGH MONEY / MAX LEVEL",
                    msgOk ? 10 : 12);
        }
        putTextUI(8, 21, "Upgrades reset when you complete the mission!", 8);
        putTextUI(8, 23, "UP/DOWN: Select   ENTER: Buy   ESC: Back", 8);
        present();

        if (KEY(VK_UP))   { if (sel > 0) sel--; Sleep(150); }
        if (KEY(VK_DOWN)) { if (sel < 3) sel++; Sleep(150); }
        if (KEY(VK_ESCAPE)) break;

        if (KEY(VK_RETURN)) {
            if (sel == 3) break;               /* BACK */

            lvl = getLevel(g, sel);
            if (lvl < MAX_UPGRADE_LEVEL && g->wallet >= upgradeCost(lvl)) {
                g->wallet -= upgradeCost(lvl);
                addLevel(g, sel);
                saveGarage(g);
                msgOk = 1;
                playSfx(SFX_BUY);
            } else {
                msgOk = 0;
                playSfx(SFX_DENY);
            }
            msgTimer = 40;
            Sleep(200);
        }
        Sleep(30);
    }

    while (KEY(VK_RETURN) || KEY(VK_ESCAPE)) Sleep(10);
}

/* ---------------- Menu: 0 = Start, 1 = Garage, 2 = Exit ---------------- */
static int showMenu(int highScore, const Garage *g) {
    static const char *items[3] = { "START GAME", "GARAGE", "EXIT" };
    int choice = 0, i;
    char buf[64];
    Mission m = missionFor(g->level);

    while (1) {
        clearScreen();
        putTextUI(14, 5, "=== MINI GTA: POLICE CHASE ===", 14);
        sprintf(buf, "HIGH SCORE: %d", highScore);
        putTextUI(20, 7, buf, 11);
        sprintf(buf, "WALLET: $%d", g->wallet);
        putTextUI(20, 8, buf, 10);

        for (i = 0; i < 3; i++) {
            sprintf(buf, "%s%s", choice == i ? "> " : "  ", items[i]);
            putTextUI(22, 10 + i * 2, buf, choice == i ? 10 : 8);
        }

        putTextUI(14, 17, "UP/DOWN: Select    ENTER: OK", 7);

        if (m.stars > 0)
            sprintf(buf, "LEVEL %d: $%d + %d STARS in %d:%02d",
                    g->level, m.goalMoney, m.stars, m.timeLimit / 60, m.timeLimit % 60);
        else
            sprintf(buf, "LEVEL %d: $%d in %d:%02d",
                    g->level, m.goalMoney, m.timeLimit / 60, m.timeLimit % 60);
        putTextUI(14, 19, buf, 11);
        putTextUI(14, 20, "v$v / v*v at the top = item is coming!", 8);
        checkSoundKey();
        putTextUI(14, 21, g_soundOn ? "M: Sound [ON]" : "M: Sound [OFF]", g_soundOn ? 10 : 12);
        present();

        if (KEY(VK_UP))   { if (choice > 0) choice--; Sleep(150); }
        if (KEY(VK_DOWN)) { if (choice < 2) choice++; Sleep(150); }
        if (KEY(VK_RETURN)) {
            while (KEY(VK_RETURN)) Sleep(10);
            return choice;
        }
        Sleep(30);
    }
}

/* ---------------- Result screen: 1 = Play again/Next, 0 = Menu, 2 = Garage ---------------- */
static int showResult(GameState st, int score, int highScore, int nextLevel) {
    char buf[64];
    Mission nm;

    clearScreen();
    switch (st) {
    case WIN:
        putTextUI(20, 8, "===== MISSION COMPLETE! =====", 10);
        putTextUI(20, 10, "You escaped the police!", 14);
        break;
    case LOSE_TIME:
        putTextUI(20, 8, "===== MISSION FAILED =====", 12);
        putTextUI(20, 10, "TIME IS UP!", 12);
        break;
    default:
        putTextUI(20, 8, "===== GAME OVER =====", 12);
        putTextUI(20, 10, "YOUR CAR IS DESTROYED!", 12);
        break;
    }
    sprintf(buf, "SCORE: %d", score);
    putTextUI(20, 12, buf, 14);
    sprintf(buf, "HIGH SCORE: %d", highScore);
    putTextUI(20, 13, buf, 11);
    if (score >= highScore && score > 0)
        putTextUI(20, 14, "NEW HIGH SCORE!", 10);

    if (nextLevel > 0) {                      /* Level တက်တဲ့အခါ */
        nm = missionFor(nextLevel);
        sprintf(buf, "*** LEVEL UP!  ->  LEVEL %d ***", nextLevel);
        putTextUI(16, 16, buf, 10);
        putTextUI(16, 17, "Your upgrades were reset. Buy them again!", 14);
        if (nm.stars > 0)
            sprintf(buf, "NEXT: $%d + %d STARS in %d:%02d",
                    nm.goalMoney, nm.stars, nm.timeLimit / 60, nm.timeLimit % 60);
        else
            sprintf(buf, "NEXT: $%d in %d:%02d",
                    nm.goalMoney, nm.timeLimit / 60, nm.timeLimit % 60);
        putTextUI(16, 18, buf, 11);
    }

    putTextUI(10, 21, nextLevel > 0 ? "R: Next level   G: Garage   ESC: Menu"
                                  : "R: Retry        G: Garage   ESC: Menu", 7);
    present();

    Sleep(600);   /* ကစားရင်း နှိပ်ထားတဲ့ key တွေ မကျော်အောင် */
    while (1) {
        if (KEY('R'))        { Sleep(200); return 1; }
        if (KEY('G'))        { Sleep(200); return 2; }
        if (KEY(VK_ESCAPE))  { Sleep(200); return 0; }
        Sleep(30);
    }
}

/* ---------------- main ---------------- */
int main(void) {
    int highScore = loadHighScore();
    int score = 0;
    int earned = 0;
    int again, choice, nextLevel;
    Garage garage;
    GameState result;

    srand((unsigned int)time(NULL));
    loadGarage(&garage);
    SetConsoleTitleA("MINI GTA: POLICE CHASE");
    system("mode con: cols=80 lines=30 >nul 2>&1");   /* Window ကို 80x30 ချိန် */
    system("cls");
    hideCursor();
    soundInit();

    while (1) {
        choice = showMenu(highScore, &garage);
        if (choice == 2) break;                      /* EXIT */
        if (choice == 1) { showGarage(&garage); continue; }   /* GARAGE */

        do {
            result = playGame(&garage, &score, &earned);

            if (result == QUIT) break;         /* ESC => Menu (ပိုက်ဆံမရ) */

            /* နိုင်ရင် ပိုက်ဆံအပြည့်၊ ရှုံးရင် တစ်ဝက် */
            nextLevel = 0;
            if (result == WIN) {
                garage.wallet += earned;
                levelUp(&garage);              /* Level တက် + upgrade အားလုံး reset */
                nextLevel = garage.level;
            } else {
                garage.wallet += earned / 2;   /* ရှုံးရင် တစ်ဝက် */
            }
            saveGarage(&garage);

            if (score > highScore) {
                highScore = score;
                saveHighScore(highScore);
            }
            again = showResult(result, score, highScore, nextLevel);
            if (again == 2) {                  /* Garage ဝင်ပြီး ဆက်ကစား */
                showGarage(&garage);
                again = 1;
            }
        } while (again);
    }

    SetConsoleTextAttribute(GetStdHandle(STD_OUTPUT_HANDLE), 7);
    system("cls");
    return 0;
}