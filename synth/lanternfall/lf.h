/*
 * Lanternfall - shared definitions.
 *
 * Synthetic test game for the game-decomp project. Written fresh for the
 * project (AI-assisted) in a deliberately old-fashioned C89 style: global
 * state, 16.16 fixed point, integer-only math, long switch-heavy functions.
 * Fully deterministic: seeded RNG, no clocks, no floats, no pointer-dependent
 * behaviour. Runs headless; every tick it can print hashes of the game state,
 * the framebuffer and the audio buffer (see lf_hash.c).
 */
#ifndef LF_H
#define LF_H

#include <stddef.h>

/* ------------------------------------------------------------------ */
/* basic types                                                         */
/* ------------------------------------------------------------------ */

typedef unsigned char byte;
typedef int boolean;
typedef int fixed;                  /* 16.16 */
typedef unsigned int uint32;

#define LF_FALSE 0
#define LF_TRUE 1

#define FRACBITS 16
#define FRACUNIT (1 << FRACBITS)
#define FRAC_HALF (FRACUNIT / 2)
#define INT2FIX(i) ((fixed)((i) * FRACUNIT))   /* multiply: shifting a negative is undefined */
#define FIX2INT(f) ((f) >> FRACBITS)

#define ANG_COUNT 1024              /* full circle */
#define ANG_MASK (ANG_COUNT - 1)
#define ANG_QUARTER (ANG_COUNT / 4)
#define ANG_HALF (ANG_COUNT / 2)

#define LF_MIN(a, b) ((a) < (b) ? (a) : (b))
#define LF_MAX(a, b) ((a) > (b) ? (a) : (b))
#define LF_ABS(a) ((a) < 0 ? -(a) : (a))

/* ------------------------------------------------------------------ */
/* world                                                               */
/* ------------------------------------------------------------------ */

#define MAP_W 96
#define MAP_H 64
#define TILE_PX 16

enum {
    TILE_VOID, TILE_FLOOR, TILE_ROCK, TILE_ORE, TILE_CRYSTAL, TILE_WATER,
    TILE_MUD, TILE_ROOTS, TILE_WALL, TILE_DOOR, TILE_BRIDGE, TILE_RUBBLE,
    NUM_TILES
};

#define TF_SOLID     0x01
#define TF_LIQUID    0x02
#define TF_MINEABLE  0x04
#define TF_BUILT     0x08
#define TF_EXPLORED  0x10
#define TF_SCORCHED  0x20
#define TF_SPAWN     0x40
#define TF_MARKED    0x80

typedef struct {
    byte type;
    byte flags;
    byte light;          /* 0..15 */
    byte amount;         /* ore/crystal left, mud depth, ... */
    short building;      /* index into lf_buildings, -1 if none */
    unsigned short region;
} tile_t;

extern tile_t lf_map[MAP_H][MAP_W];

/* ------------------------------------------------------------------ */
/* entities                                                            */
/* ------------------------------------------------------------------ */

#define MAX_ENTS 384
#define MAX_PATH 64

enum {
    EK_NONE, EK_PLAYER, EK_DRONE, EK_GLOOMLING, EK_GLOOMBRUTE, EK_WISP,
    EK_CARAVAN, EK_BOLT, EK_SPORE, EK_PICKUP, EK_MOTH, NUM_EKINDS
};

enum {
    ES_IDLE, ES_WANDER, ES_SEEK, ES_ATTACK, ES_FLEE, ES_GATHER, ES_RETURN,
    ES_BUILD, ES_REPAIR, ES_DEAD, ES_TRAVEL, ES_STUNNED, NUM_ESTATES
};

#define EF_ACTIVE    0x0001
#define EF_SOLID     0x0002
#define EF_SHOOTABLE 0x0004
#define EF_HOSTILE   0x0008
#define EF_FLYING    0x0010
#define EF_CARRYING  0x0020
#define EF_BURNING   0x0040
#define EF_HASPATH   0x0080
#define EF_SELECTED  0x0100
#define EF_PROJECTILE 0x0200

typedef struct {
    int kind;
    int flags;
    fixed x, y;
    fixed vx, vy;
    fixed radius;
    int angle;
    int health, maxhealth;
    int state;
    int timer;
    int target;          /* entity index, -1 none */
    int goal_x, goal_y;  /* tile */
    int team;
    int carry_item, carry_count;
    int anim;
    int cooldown;
    int path_len, path_pos;
    short path[MAX_PATH]; /* tile index y*MAP_W+x */
    int param[4];
    int next_in_cell;    /* spatial grid chain */
} entity_t;

extern entity_t lf_ents[MAX_ENTS];
extern int lf_num_ents;          /* high-water mark */
extern int lf_player;            /* entity index of the player */

typedef struct {
    int maxhealth;
    fixed radius;
    fixed speed;
    int flags;
    int damage;
    int sight;           /* tiles */
    int light_fear;      /* light level it avoids, 0 = none */
    int sprite;
} ekind_info_t;

extern const ekind_info_t lf_ekind_info[NUM_EKINDS];

/* ------------------------------------------------------------------ */
/* items, buildings                                                    */
/* ------------------------------------------------------------------ */

enum {
    IT_NONE, IT_ORE, IT_CRYSTAL, IT_OIL, IT_WICK, IT_GLASS, IT_LAMP_KIT,
    IT_BOLTS, IT_MEDKIT, IT_FOOD, IT_PLANK, IT_GEAR, NUM_ITEMS
};

#define INV_SLOTS 10
#define MAX_STACK 99

typedef struct {
    int item;
    int count;
} slot_t;

extern slot_t lf_inventory[INV_SLOTS];
extern int lf_inv_selected;

enum {
    BK_NONE, BK_LAMP, BK_GENERATOR, BK_TURRET, BK_STORAGE, BK_WORKSHOP,
    BK_WALL, BK_BEACON, BK_FARM, BK_PYLON, NUM_BKINDS
};

#define MAX_BUILDINGS 128

typedef struct {
    int kind;
    int tx, ty;
    int hp, maxhp;
    int progress;        /* 0..100 construction */
    int level;
    int powered;
    int fuel;
    int timer;
    int network;
    int stock[4];
    int active;
} building_t;

extern building_t lf_buildings[MAX_BUILDINGS];
extern int lf_num_buildings;

typedef struct {
    const char *name;
    int maxhp;
    int build_time;
    int cost_item[2];
    int cost_count[2];
    int power;           /* +supply / -demand */
    int light_radius;
} bkind_info_t;

extern const bkind_info_t lf_bkind_info[NUM_BKINDS];

/* ------------------------------------------------------------------ */
/* game state                                                          */
/* ------------------------------------------------------------------ */

enum { GS_TITLE, GS_PLAYING, GS_PAUSED, GS_SHOP, GS_GAMEOVER, GS_VICTORY, GS_BRIEFING };

typedef struct {
    int seed;
    int difficulty;      /* 0..3 */
    int map_style;       /* 0 caves, 1 rooms, 2 marsh */
    int script;          /* level script id, -1 none */
    int weather_bias;
    int max_ticks;
} scenario_t;

extern int lf_gamestate;
extern int lf_tick;
extern int lf_daytime;           /* 0..DAY_LENGTH-1 */
extern int lf_day;
extern int lf_score;
extern int lf_difficulty;
extern scenario_t lf_scenario;
extern int lf_core_tx, lf_core_ty;   /* colony centre: player start / first beacon */

#define DAY_LENGTH 1200
#define NIGHT_START 760
#define TICKS_PER_SECOND 30

/* input */
#define BT_UP     0x0001
#define BT_DOWN   0x0002
#define BT_LEFT   0x0004
#define BT_RIGHT  0x0008
#define BT_USE    0x0010
#define BT_FIRE   0x0020
#define BT_BUILD  0x0040
#define BT_MENU   0x0080
#define BT_NEXT   0x0100
#define BT_PREV   0x0200
#define BT_OK     0x0400
#define BT_CANCEL 0x0800
#define BT_MAP    0x1000

typedef struct {
    int buttons;
    int cursor_x, cursor_y;  /* tile */
} input_t;

extern input_t lf_input, lf_prev_input;

/* screen */
#define SCREEN_W 320
#define SCREEN_H 200
#define VIEW_H 168
extern byte lf_screen[SCREEN_H][SCREEN_W];
extern byte lf_palette[256][3];
extern int lf_cam_x, lf_cam_y;   /* pixels */

/* audio */
#define AUDIO_RATE 8000
#define AUDIO_PER_TICK (AUDIO_RATE / TICKS_PER_SECOND)
extern short lf_audio_buf[AUDIO_PER_TICK + 1];

/* ------------------------------------------------------------------ */
/* lf_fixed.c                                                          */
/* ------------------------------------------------------------------ */
void F_Init(void);
fixed F_Mul(fixed a, fixed b);
fixed F_Div(fixed a, fixed b);
fixed F_Sin(int ang);
fixed F_Cos(int ang);
fixed F_Sqrt(fixed v);
int F_ISqrt(uint32 v);
int F_Atan2(fixed dy, fixed dx);
fixed F_Dist(fixed dx, fixed dy);
fixed F_ApproxDist(fixed dx, fixed dy);
fixed F_Lerp(fixed a, fixed b, fixed t);
fixed F_Clamp(fixed v, fixed lo, fixed hi);
int F_AngleDiff(int a, int b);
int F_TurnTowards(int cur, int want, int step);
fixed F_SmoothStep(fixed t);
int F_Log2(uint32 v);
fixed F_FromRatio(int num, int den);

/* lf_rand.c */
void R_Seed(uint32 seed);
uint32 R_Next(void);
int R_Range(int lo, int hi);
int R_Chance(int percent);
fixed R_Fixed(void);
int R_Angle(void);
int R_Weighted(const int *weights, int n);
void R_Shuffle(int *a, int n);
uint32 R_State(void);
void R_SetState(uint32 s);
int R_Noise2(int x, int y, int salt);
int R_SmoothNoise(int x, int y, int scale, int salt);
int R_Dice(int count, int sides);

/* lf_mem.c */
void M_Init(void);
void *M_Alloc(int size, int tag);
void M_Free(void *p);
void M_FreeTag(int tag);
int M_Used(void);
int M_Largest(void);
int M_CheckHeap(void);
void M_Copy(void *dst, const void *src, int n);
void M_Set(void *dst, int v, int n);
int M_Compare(const void *a, const void *b, int n);

enum { TAG_STATIC = 1, TAG_LEVEL, TAG_TEMP, TAG_SCRIPT, TAG_SAVE };

/* lf_str.c */
int S_Len(const char *s);
void S_Copy(char *dst, const char *src, int max);
void S_Cat(char *dst, const char *src, int max);
int S_Cmp(const char *a, const char *b);
int S_CaseCmp(const char *a, const char *b);
int S_ToInt(const char *s, int *out);
int S_FromInt(char *buf, int max, int v);
int S_Format(char *buf, int max, const char *fmt, ...);
uint32 S_Hash(const char *s);
int S_IsSpace(int c);
int S_IsDigit(int c);
int S_IsAlpha(int c);
const char *S_SkipSpace(const char *s);
int S_NextToken(const char **sp, char *tok, int max);
int S_FixedToStr(char *buf, int max, fixed v);
void S_Upper(char *s);
int S_PadLeft(char *buf, int max, const char *s, int width);

/* lf_map.c */
void MAP_Clear(int type);
tile_t *MAP_Tile(int x, int y);
int MAP_InBounds(int x, int y);
int MAP_Type(int x, int y);
void MAP_SetType(int x, int y, int type);
int MAP_Solid(int x, int y);
int MAP_Walkable(int x, int y, int flying);
int MAP_MoveCost(int x, int y);
int MAP_CountAround(int x, int y, int type, int radius);
int MAP_LineOfSight(int x0, int y0, int x1, int y1);
int MAP_Raycast(fixed x, fixed y, int ang, fixed maxdist, fixed *hitx, fixed *hity);
int MAP_FloodRegions(void);
int MAP_RegionSize(int region);
int MAP_NearestOfType(int x, int y, int type, int maxr, int *ox, int *oy);
int MAP_Mine(int x, int y, int power);
void MAP_Explore(int cx, int cy, int radius);
int MAP_ExploredPercent(void);
void MAP_Scorch(int cx, int cy, int radius);
int MAP_TileFlags(int type);
int MAP_Index(int x, int y);
void MAP_FromIndex(int idx, int *x, int *y);
int MAP_Checksum(void);
int MAP_RandomFloor(int *ox, int *oy, int tries);

/* lf_gen.c */
void GEN_Level(const scenario_t *sc);
void GEN_Caves(int fill, int steps);
void GEN_Rooms(int count);
void GEN_Marsh(void);
void GEN_River(int horizontal);
void GEN_PlaceOre(int veins, int type);
void GEN_Smooth(int passes);
void GEN_Connect(void);
void GEN_Border(void);
int GEN_FindStart(int *ox, int *oy);
void GEN_PlaceSpawns(int count, int sx, int sy);
void GEN_Decorate(void);
void GEN_Carve(int x0, int y0, int x1, int y1, int width);
void GEN_Blob(int cx, int cy, int r, int type);

/* lf_path.c */
int PATH_Find(int sx, int sy, int gx, int gy, int flying, short *out, int max);
int PATH_Heuristic(int x0, int y0, int x1, int y1);
void PATH_BuildFlowField(int gx, int gy);
int PATH_FlowDir(int x, int y, int *dx, int *dy);
int PATH_FlowDist(int x, int y);
int PATH_Smooth(short *path, int len, int flying);
int PATH_Reachable(int sx, int sy, int gx, int gy);
void PATH_ResetStats(void);
int PATH_Expanded(void);

/* lf_ent.c */
void E_Init(void);
int E_Spawn(int kind, fixed x, fixed y);
void E_Remove(int id);
entity_t *E_Get(int id);
int E_Alive(int id);
int E_Count(int kind);
int E_CountHostile(void);
void E_Damage(int id, int amount, int source);
void E_Heal(int id, int amount);
void E_Kill(int id, int source);
void E_GridRebuild(void);
int E_QueryRadius(fixed x, fixed y, fixed r, int *out, int max, int flags);
int E_Nearest(fixed x, fixed y, fixed maxr, int kindmask, int excl);
int E_NearestHostile(fixed x, fixed y, fixed maxr);
void E_SetPath(int id, const short *path, int len);
int E_NextWaypoint(int id, fixed *wx, fixed *wy);
void E_ThinkAll(void);
int E_TileX(const entity_t *e);
int E_TileY(const entity_t *e);
fixed E_DistTo(const entity_t *a, const entity_t *b);
void E_FaceTowards(entity_t *e, fixed x, fixed y, int step);
int E_Compact(void);

/* lf_phys.c */
void P_Move(entity_t *e);
int P_TryMove(entity_t *e, fixed nx, fixed ny);
int P_TileCollide(fixed x, fixed y, fixed r, int flying);
int P_EntityCollide(int id, fixed x, fixed y);
void P_Push(entity_t *e, int ang, fixed force);
void P_Friction(entity_t *e);
void P_Thrust(entity_t *e, int ang, fixed speed);
int P_FireBolt(int owner, int ang, fixed speed, int damage);
void P_BoltThink(int id);
void P_SporeThink(int id);
void P_SeparateCrowd(int id);
void P_ClampSpeed(entity_t *e, fixed maxspeed);
void P_Explode(fixed x, fixed y, fixed radius, int damage, int source);

/* lf_ai.c */
void AI_Think(int id);
void AI_GloomThink(int id);
void AI_BruteThink(int id);
void AI_WispThink(int id);
void AI_DroneThink(int id);
void AI_CaravanThink(int id);
void AI_MothThink(int id);
void AI_PickupThink(int id);
int AI_FindDarkTile(int x, int y, int radius, int *ox, int *oy);
int AI_FindTarget(int id);
int AI_PathTo(int id, int tx, int ty);
int AI_FollowPath(int id);
void AI_Wander(int id);
int AI_LightAt(fixed x, fixed y);
void AI_Alert(fixed x, fixed y, fixed radius, int target);
int AI_DroneTask(int id);
void AI_SetState(int id, int state, int timer);

/* lf_player.c */
void PL_Spawn(int tx, int ty);
void PL_Think(int id);
void PL_HandleMove(entity_t *e);
void PL_HandleUse(entity_t *e);
void PL_HandleFire(entity_t *e);
void PL_HandleBuild(entity_t *e);
int PL_AimAngle(const entity_t *e);
int PL_CursorDist(const entity_t *e);
void PL_Die(void);
int PL_Pickup(int pickup);
void PL_UseItem(int slot);
int PL_Interact(int tx, int ty);
int PL_IsAlive(void);
int PL_BuildKind(void);
void PL_Respawn(void);

/* lf_items.c */
const char *IT_Name(int item);
int IT_Value(int item);
void INV_Clear(void);
int INV_Add(int item, int count);
int INV_Remove(int item, int count);
int INV_Count(int item);
int INV_FreeSlots(void);
void INV_Sort(void);
int INV_SelectNext(int dir);
int INV_Merge(void);
int CRAFT_Can(int recipe);
int CRAFT_Do(int recipe);
int CRAFT_Count(void);
const char *CRAFT_Name(int recipe);
int CRAFT_Best(void);
int IT_DropAt(int item, int count, fixed x, fixed y);
int INV_Weight(void);
int INV_Encode(int *out, int max);
void INV_Decode(const int *in, int n);

/* lf_build.c */
void B_Init(void);
int B_CanPlace(int kind, int tx, int ty);
int B_Place(int kind, int tx, int ty);
void B_Remove(int b);
void B_Damage(int b, int amount);
void B_ThinkAll(void);
void B_LampThink(building_t *b);
void B_TurretThink(building_t *b, int index);
void B_GeneratorThink(building_t *b);
void B_FarmThink(building_t *b);
void B_WorkshopThink(building_t *b);
void B_BeaconThink(building_t *b);
int B_At(int tx, int ty);
int B_Nearest(int tx, int ty, int kind, int maxr);
int B_Count(int kind);
int B_Upgrade(int b);
int B_Repair(int b, int amount);
int B_Store(int b, int item, int count);
int B_Take(int b, int item, int count);
int B_Unfinished(int tx, int ty, int maxr);
int B_Progress(int b, int amount);
int B_ColonyCount(int item);
int B_ColonyTake(int item, int count);

/* lf_power.c */
void PW_Rebuild(void);
int PW_NetworkCount(void);
int PW_Supply(int net);
int PW_Demand(int net);
void PW_Distribute(void);
int PW_IsPowered(int b);
int PW_TotalSupply(void);
int PW_Connected(int a, int b);

/* lf_light.c */
void L_Clear(void);
void L_Recompute(void);
void L_AddSource(int tx, int ty, int level);
int L_At(int tx, int ty);
int L_Ambient(void);
int L_IsNight(void);
void L_Flicker(void);
int L_Shade(int color, int level);
int L_LitPercent(void);

/* lf_weather.c */
void W_Init(int bias);
void W_Tick(void);
int W_Kind(void);
int W_Intensity(void);
int W_WindAngle(void);
fixed W_WindForce(void);
int W_Visibility(void);
const char *W_Name(void);
void W_Force(int kind, int duration);
enum { WX_CLEAR, WX_RAIN, WX_FOG, WX_STORM, WX_EMBERS, NUM_WEATHER };

/* lf_econ.c */
void EC_Init(void);
void EC_Tick(void);
int EC_Price(int item);
int EC_Buy(int item, int count);
int EC_Sell(int item, int count);
int EC_Coins(void);
void EC_AddCoins(int n);
void EC_CaravanArrive(int id);
int EC_Demand(int item);
void EC_Shock(int item, int percent);
int EC_NetWorth(void);
int EC_Upkeep(void);

/* lf_events.c */
void EV_Init(void);
void EV_Push(int kind, int a, int b, int delay);
void EV_Tick(void);
int EV_Pending(void);
void EV_ScheduleWaves(void);
void EV_SpawnWave(int strength);
void EV_Dispatch(int kind, int a, int b);
int EV_NextWaveIn(void);
enum { EV_WAVE, EV_CARAVAN, EV_QUAKE, EV_MESSAGE, EV_SCRIPT, EV_BLOOM, EV_COLLAPSE, NUM_EVENTS };

/* lf_vm.c */
int VM_Compile(const char *src, int *code, int max);
void VM_Load(int script);
void VM_Run(int budget);
int VM_Running(void);
int VM_Var(int idx);
void VM_SetVar(int idx, int v);
int VM_Disasm(const int *code, int pc, char *buf, int max);
const char *VM_Source(int script);
int VM_NumScripts(void);

/* lf_render.c */
void RD_Init(void);
void RD_Frame(void);
void RD_Clear(byte color);
void RD_Pixel(int x, int y, byte c);
void RD_HLine(int x0, int x1, int y, byte c);
void RD_VLine(int x, int y0, int y1, byte c);
void RD_Line(int x0, int y0, int x1, int y1, byte c);
void RD_Rect(int x, int y, int w, int h, byte c);
void RD_FillRect(int x, int y, int w, int h, byte c);
void RD_Circle(int cx, int cy, int r, byte c);
void RD_FillCircle(int cx, int cy, int r, byte c);
void RD_Tile(int tx, int ty, int sx, int sy);
void RD_World(void);
void RD_Entities(void);
void RD_Sprite(int sprite, int sx, int sy, int frame, int tint);
void RD_Buildings(void);
void RD_Minimap(int x, int y);
void RD_Lighting(void);
void RD_WeatherOverlay(void);
void RD_UpdateCamera(void);
void RD_BuildPalette(void);
void RD_Dither(int x, int y, int w, int h, byte c);
int RD_WorldToScreen(fixed wx, fixed wy, int *sx, int *sy);

/* lf_font.c */
int FN_Char(int x, int y, int ch, byte color);
int FN_Text(int x, int y, const char *s, byte color);
int FN_TextWidth(const char *s);
int FN_Centered(int y, const char *s, byte color);
int FN_Wrapped(int x, int y, int w, const char *s, byte color);
int FN_Number(int x, int y, int v, byte color);

/* lf_ui.c */
void UI_Init(void);
void UI_Tick(void);
void UI_Draw(void);
void UI_DrawHUD(void);
void UI_Message(const char *msg, int ticks);
void UI_DrawMenu(void);
int UI_MenuActive(void);
void UI_OpenMenu(int menu);
void UI_CloseMenu(void);
void UI_DrawBar(int x, int y, int w, int v, int max, byte c);
void UI_DrawInventory(void);
void UI_DrawShop(void);
void UI_DrawBriefing(void);
void UI_DrawGameOver(void);
enum { MENU_NONE, MENU_MAIN, MENU_BUILD, MENU_CRAFT, MENU_OPTIONS, MENU_SAVE, NUM_MENUS };

/* lf_particle.c */
void PT_Init(void);
void PT_Spawn(fixed x, fixed y, int kind, int count);
void PT_Tick(void);
void PT_Draw(void);
int PT_Count(void);
void PT_Burst(fixed x, fixed y, int color, int count, fixed speed);
void PT_Rain(int intensity);

/* lf_audio.c */
void AU_Init(void);
void AU_Play(int sound, fixed x, fixed y);
void AU_Mix(void);
void AU_StopAll(void);
int AU_Active(void);
void AU_Music(int on);
enum { SND_STEP, SND_MINE, SND_SHOOT, SND_HIT, SND_BUILD, SND_DIE, SND_PICKUP, SND_ALARM,
       SND_COIN, SND_THUNDER, SND_UI, NUM_SOUNDS };

/* lf_save.c */
int SV_Save(byte *buf, int max);
int SV_Load(const byte *buf, int len);
uint32 SV_Checksum(const byte *buf, int len);
int SV_Slot(int slot);
int SV_SaveSlot(int slot);
int SV_LoadSlot(int slot);

/* lf_replay.c */
void RP_Begin(int scenario);
void RP_Input(input_t *in);
int RP_NumScenarios(void);
const scenario_t *RP_Scenario(int n);
int RP_Goal(void);

/* lf_hash.c */
uint32 H_State(void);
uint32 H_Frame(void);
uint32 H_Audio(void);
void H_Begin(uint32 *h);
void H_Int(uint32 *h, int v);
void H_Bytes(uint32 *h, const void *p, int n);
uint32 H_Entity(const entity_t *e);
uint32 H_Building(const building_t *b);

/* lf_stats.c */
void ST_Init(void);
void ST_Event(int stat, int amount);
int ST_Get(int stat);
void ST_CheckAchievements(void);
int ST_Achievements(void);
const char *ST_Name(int stat);
int ST_Rating(void);
enum { STAT_KILLS, STAT_MINED, STAT_BUILT, STAT_CRAFTED, STAT_DEATHS, STAT_SHOTS, STAT_HITS,
       STAT_TRADES, STAT_LAMPS_LIT, STAT_DAYS, STAT_DAMAGE_TAKEN, STAT_STEPS, NUM_STATS };

/* lf_quest.c */
void Q_Init(int difficulty);
void Q_Tick(void);
int Q_Active(void);
int Q_Progress(int q);
int Q_Target(int q);
int Q_Done(int q);
const char *Q_Text(int q);
int Q_AllDone(void);
void Q_Reward(int q);
int Q_Count(void);

/* lf_terrain.c */
void T_Init(void);
void T_Tick(void);
void T_RainFlood(int y0, int y1);
void T_DryMud(int y0, int y1);
void T_GrowRoots(int y0, int y1);
void T_SpreadFire(void);
void T_Ignite(int tx, int ty);
int T_Burning(int tx, int ty);
int T_FireCount(void);
void T_SettleRubble(int y0, int y1);
int T_CountType(int type);
int T_Wetness(void);
int T_Changes(void);

/* lf_jobs.c */
enum { JOB_NONE, JOB_BUILD, JOB_REPAIR, JOB_REFUEL, JOB_MINE, JOB_HAUL, NUM_JOBKINDS };
void JOB_Init(void);
int JOB_Post(int kind, int tx, int ty, int target, int priority);
void JOB_Cancel(int job);
int JOB_Claim(int drone);
void JOB_Release(int drone);
void JOB_Complete(int drone);
int JOB_Of(int drone);
int JOB_Kind(int job);
int JOB_Target(int job);
void JOB_Pos(int job, int *tx, int *ty);
int JOB_Count(int kind);
void JOB_Refresh(void);
int JOB_Find(int kind, int target);
int JOB_Score(int job, int drone);
void JOB_Expire(void);

/* lf_log.c */
void LOG_Init(void);
void LOG_Add(const char *msg);
void LOG_Addf(const char *fmt, int a, int b);
int LOG_Count(void);
const char *LOG_Get(int back);
void LOG_Clear(void);
void LOG_Draw(int x, int y, int lines);
int LOG_Repeats(void);

/* lf_research.c */
enum { TECH_BRIGHT_WICKS, TECH_HARD_BOLTS, TECH_FAST_DRONES, TECH_DEEP_PICKS, TECH_BIG_CRATES,
       TECH_SOLAR_GLASS, TECH_TRIPWIRES, TECH_MEDICINE, NUM_TECHS };
void RS_Init(void);
void RS_Tick(void);
int RS_Points(void);
int RS_Has(int tech);
int RS_Cost(int tech);
const char *RS_Name(int tech);
int RS_Unlock(int tech);
int RS_NextAffordable(void);
int RS_Bonus(int what);
int RS_Count(void);
int RS_Progress(void);
enum { BONUS_LAMP, BONUS_BOLT, BONUS_DRONE, BONUS_MINE, BONUS_STORAGE, BONUS_HEAL };

/* lf_spawn.c */
typedef struct { int kind; int x, y; int elite; } spawnorder_t;
int SP_Budget(int day, int difficulty);
int SP_Cost(int kind);
int SP_Plan(int budget, spawnorder_t *out, int max);
int SP_PickSpawnPoint(int *ox, int *oy, int salt);
void SP_Formation(spawnorder_t *orders, int n, int cx, int cy, int shape);
int SP_Commit(const spawnorder_t *orders, int n);
void SP_MakeElite(int id);
int SP_Darkness(int tx, int ty);
int SP_LastWaveSize(void);

/* lf_check.c */
void CK_Run(void);
int CK_Entities(void);
int CK_Buildings(void);
int CK_Map(void);
int CK_Inventory(void);
int CK_Power(void);
int CK_Heap(void);
int CK_Failures(void);
uint32 CK_Signature(void);

/* lf_fx.c */
void FX_Init(void);
void FX_Shake(int strength, int ticks);
void FX_Flash(int color, int ticks);
void FX_Tick(void);
void FX_ApplyCamera(int *cx, int *cy);
void FX_Draw(void);
int FX_Active(void);

/* lf_game.c */
void G_Init(const scenario_t *sc);
void G_Ticker(void);
void G_NewDay(void);
void G_CheckEnd(void);
void G_SetState(int state);
int G_Running(void);
void G_Restart(void);
const char *G_StateName(void);

#endif
