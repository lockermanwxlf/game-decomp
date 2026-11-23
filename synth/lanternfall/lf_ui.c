/*
 * lf_ui.c - HUD, messages, menus (title, pause, build, craft, options, save),
 * the trading screen, briefing and game over.
 */
#include "lf.h"

#define HUD_Y VIEW_H
#define MAX_MENU_ITEMS 8

static char message[64];
static int message_ticks;
static int menu, menu_sel;
static int shop_sel;
static int option_music = 1, option_minimap = 1, option_debug;
static int save_slot_sel;

static void draw_debug(void);

typedef struct {
    const char *title;
    int count;
    const char *items[MAX_MENU_ITEMS];
} menudef_t;

static const menudef_t menus[NUM_MENUS] = {
    { "", 0, { 0 } },
    { "lanternfall", 6, { "resume", "build", "craft", "options", "save / load", "quit to title" } },
    { "build", NUM_BKINDS - 1, { "lamp", "generator", "turret", "storage", "workshop", "wall", "beacon", "farm" } },
    { "craft", 7, { 0 } },                    /* labels come from CRAFT_Name */
    { "options", 4, { "music", "minimap", "script debug", "back" } },
    { "save", 4, { "save slot 1", "save slot 2", "load slot 1", "load slot 2" } },
};

void UI_Init(void)
{
    message[0] = 0;
    message_ticks = 0;
    menu = MENU_NONE;
    menu_sel = 0;
    shop_sel = IT_ORE;
}

void UI_Message(const char *msg, int ticks)
{
    LOG_Add(msg);
    S_Copy(message, msg, sizeof message);
    message_ticks = ticks;
}

int UI_MenuActive(void)
{
    return menu != MENU_NONE;
}

void UI_OpenMenu(int m)
{
    if (m <= MENU_NONE || m >= NUM_MENUS)
        return;
    menu = m;
    menu_sel = 0;
    AU_Play(SND_UI, 0, 0);
}

void UI_CloseMenu(void)
{
    menu = MENU_NONE;
    if (lf_gamestate == GS_PAUSED)
        G_SetState(GS_PLAYING);
}

static int pressed(int bt)
{
    return (lf_input.buttons & bt) && !(lf_prev_input.buttons & bt);
}

/* act on the selected entry of the open menu */
static void menu_activate(void)
{
    switch (menu)
    {
    case MENU_MAIN:
        switch (menu_sel)
        {
        case 0: UI_CloseMenu(); break;
        case 1: UI_OpenMenu(MENU_BUILD); break;
        case 2: UI_OpenMenu(MENU_CRAFT); break;
        case 3: UI_OpenMenu(MENU_OPTIONS); break;
        case 4: UI_OpenMenu(MENU_SAVE); break;
        case 5:
            menu = MENU_NONE;
            G_SetState(GS_TITLE);
            break;
        }
        break;
    case MENU_BUILD:
    {
        entity_t *p = E_Get(lf_player);

        if (p != NULL && B_Place(menu_sel + 1, E_TileX(p) + 1, E_TileY(p)) >= 0)
        {
            UI_Message("placed", 30);
            ST_Event(STAT_BUILT, 1);
            UI_CloseMenu();
        }
        else
        {
            UI_Message("cannot build here", 30);
        }
        break;
    }
    case MENU_CRAFT:
        if (!CRAFT_Do(menu_sel))
            UI_Message("missing ingredients", 30);
        break;
    case MENU_OPTIONS:
        switch (menu_sel)
        {
        case 0:
            option_music = !option_music;
            AU_Music(option_music);
            break;
        case 1: option_minimap = !option_minimap; break;
        case 2: option_debug = !option_debug; break;
        default: UI_OpenMenu(MENU_MAIN); break;
        }
        break;
    case MENU_SAVE:
        save_slot_sel = menu_sel & 1;
        if (menu_sel < 2)
            UI_Message(SV_SaveSlot(save_slot_sel) ? "saved" : "save failed", 40);
        else
            UI_Message(SV_LoadSlot(save_slot_sel) ? "loaded" : "nothing to load", 40);
        UI_CloseMenu();
        break;
    default:
        break;
    }
}

static void shop_tick(void)
{
    if (pressed(BT_UP))
        shop_sel = shop_sel > IT_ORE ? shop_sel - 1 : NUM_ITEMS - 1;
    if (pressed(BT_DOWN))
        shop_sel = shop_sel < NUM_ITEMS - 1 ? shop_sel + 1 : IT_ORE;
    if (pressed(BT_LEFT))
        EC_Sell(shop_sel, 1);
    if (pressed(BT_RIGHT))
        EC_Buy(shop_sel, 1);
    if (pressed(BT_CANCEL) || pressed(BT_MENU))
        G_SetState(GS_PLAYING);
}

void UI_Tick(void)
{
    if (message_ticks > 0)
        message_ticks--;

    switch (lf_gamestate)
    {
    case GS_TITLE:
        if (pressed(BT_OK))
            G_SetState(GS_BRIEFING);
        return;
    case GS_BRIEFING:
        if (pressed(BT_OK))
            G_SetState(GS_PLAYING);
        return;
    case GS_SHOP:
        shop_tick();
        return;
    case GS_GAMEOVER:
    case GS_VICTORY:
        if (pressed(BT_OK))
            G_Restart();
        return;
    default:
        break;
    }

    if (menu == MENU_NONE)
    {
        if (pressed(BT_MENU) && lf_gamestate == GS_PLAYING)
        {
            G_SetState(GS_PAUSED);
            UI_OpenMenu(MENU_MAIN);
        }
        return;
    }
    if (pressed(BT_UP))
        menu_sel = (menu_sel + menus[menu].count - 1) % menus[menu].count;
    if (pressed(BT_DOWN))
        menu_sel = (menu_sel + 1) % menus[menu].count;
    if (pressed(BT_OK))
        menu_activate();
    else if (pressed(BT_CANCEL))
    {
        if (menu == MENU_MAIN)
            UI_CloseMenu();
        else
        {
            menu = MENU_MAIN;
            menu_sel = 0;
        }
    }
}

void UI_DrawBar(int x, int y, int w, int v, int max, byte c)
{
    int fill;

    if (max <= 0)
        return;
    fill = LF_MAX(0, LF_MIN(w, FIX2INT(F_FromRatio(v, max) * w)));
    RD_FillRect(x, y, w, 2, 0x02);
    RD_FillRect(x, y, fill, 2, c);
}

void UI_DrawInventory(void)
{
    int i, x = 4, y = HUD_Y + 18;

    for (i = 0; i < INV_SLOTS; i++)
    {
        byte frame = (byte)(i == lf_inv_selected ? 0xdf : 0xe6);

        RD_Rect(x + i * 18, y, 16, 12, frame);
        if (lf_inventory[i].item == IT_NONE)
            continue;
        RD_FillRect(x + i * 18 + 2, y + 2, 4, 4, (byte)(0x30 + lf_inventory[i].item * 16 % 256 + 12));
        FN_Number(x + i * 18 + 6, y + 6, lf_inventory[i].count, 0xdf);
    }
}

void UI_DrawHUD(void)
{
    char buf[48];
    entity_t *p = E_Get(lf_player);
    int clock;

    RD_FillRect(0, HUD_Y, SCREEN_W, SCREEN_H - HUD_Y, 0xe2);
    RD_HLine(0, SCREEN_W - 1, HUD_Y, 0xe9);
    if (p != NULL)
    {
        FN_Text(4, HUD_Y + 3, "hp", 0xdc);
        UI_DrawBar(16, HUD_Y + 4, 60, p->health, p->maxhealth, 0xbc);
    }
    clock = lf_daytime * 24 / DAY_LENGTH;
    S_Format(buf, sizeof buf, "day %d  %2d:00", lf_day + 1, (clock + 6) % 24);
    FN_Text(84, HUD_Y + 3, buf, L_IsNight() ? 0xa9 : 0x9e);
    S_Format(buf, sizeof buf, "coins %d", EC_Coins());
    FN_Text(160, HUD_Y + 3, buf, 0x9f);
    FN_Text(84, HUD_Y + 10, W_Name(), 0xdb);
    S_Format(buf, sizeof buf, "score %d", lf_score);
    FN_Text(160, HUD_Y + 10, buf, 0xdb);
    UI_DrawInventory();
    if (option_minimap)
        RD_Minimap(SCREEN_W - MAP_W / 2 - 2, HUD_Y - MAP_H / 2 - 2);
    if (message_ticks > 0)
        FN_Centered(4, message, (byte)(0xd0 | LF_MIN(15, message_ticks)));
    if (Q_Active() >= 0)
    {
        S_Format(buf, sizeof buf, "%s %d/%d", Q_Text(Q_Active()), Q_Progress(Q_Active()), Q_Target(Q_Active()));
        FN_Text(4, 12, buf, 0xcd);
    }
    if (L_IsNight() && EV_NextWaveIn() > 0)
    {
        S_Format(buf, sizeof buf, "wave in %d (last %d)", EV_NextWaveIn() / TICKS_PER_SECOND, SP_LastWaveSize());
        FN_Text(SCREEN_W - 60, 12, buf, 0xb9);
    }
    if (option_debug)
        draw_debug();
}

/* script/AI/audio internals, toggled from the options menu */
static void draw_debug(void)
{
    char buf[48];
    int *code, n;

    S_Format(buf, sizeof buf, "vm v0=%d v1=%d goal %d", VM_Var(0), VM_Var(1), RP_Goal());
    FN_Text(4, 20, buf, 0xe9);
    S_Format(buf, sizeof buf, "wind %f voices %d astar %d", W_WindForce(), AU_Active(), PATH_Expanded());
    FN_Text(4, 26, buf, 0xe9);
    S_Format(buf, sizeof buf, "nets %d supply %d jobs %d fires %d", PW_NetworkCount(), PW_TotalSupply(),
             JOB_Count(JOB_NONE), T_FireCount());
    FN_Text(4, 32, buf, 0xe9);
    S_Format(buf, sizeof buf, "tech %s  roots %d  terrain %d  fx %d", RS_Name(RS_NextAffordable()),
             T_CountType(TILE_ROOTS), T_Changes(), FX_Active());
    FN_Text(4, 44, buf, 0xe9);
    if (lf_scenario.script < 0 || !VM_Running())
        return;
    code = M_Alloc(512 * (int)sizeof(int), TAG_TEMP);
    if (code == NULL)
        return;
    n = VM_Compile(VM_Source(lf_scenario.script), code, 512);
    if (n > 0)
    {
        VM_Disasm(code, (lf_tick / 30) % 2 == 0 ? 0 : 2, buf, sizeof buf);
        FN_Text(4, 38, buf, 0xe9);
    }
    M_Free(code);
}

void UI_DrawMenu(void)
{
    const menudef_t *m = &menus[menu];
    int i, x = 100, y = 40, h = 14 + m->count * 8;
    char buf[40];

    RD_FillRect(x - 6, y - 8, 132, h, 0xe3);
    RD_Rect(x - 6, y - 8, 132, h, 0xea);
    FN_Text(x, y - 4, m->title, 0x9f);
    for (i = 0; i < m->count; i++)
    {
        const char *label = m->items[i];

        if (menu == MENU_OPTIONS && i < 3)
        {
            int on = i == 0 ? option_music : i == 1 ? option_minimap : option_debug;

            S_Format(buf, sizeof buf, "%s: %s", label, on ? "on" : "off");
            label = buf;
        }
        else if (menu == MENU_SAVE && i < 2)
        {
            S_Format(buf, sizeof buf, "%s%s", label, SV_Slot(i) ? " (used)" : "");
            label = buf;
        }
        else if (menu == MENU_CRAFT)
        {
            S_Format(buf, sizeof buf, "%s%s", CRAFT_Name(i), CRAFT_Can(i) ? "" : " (missing)");
            label = buf;
        }
        if (i == menu_sel)
            FN_Text(x - 4, y + 6 + i * 8, ">", 0x9f);
        FN_Text(x + 2, y + 6 + i * 8, label, (byte)(i == menu_sel ? 0xdf : 0xd9));
    }
}

void UI_DrawShop(void)
{
    int i, y = 30;
    char buf[48];

    RD_FillRect(60, 20, 200, 130, 0xe3);
    RD_Rect(60, 20, 200, 130, 0xea);
    FN_Centered(24, "caravan trade  < sell   buy >", 0x9f);
    for (i = IT_ORE; i < NUM_ITEMS; i++)
    {
        S_Format(buf, sizeof buf, "%s %d%%", IT_Name(i), EC_Demand(i));
        FN_Text(72, y + i * 9, buf, (byte)(i == shop_sel ? 0xdf : 0xd9));
        S_Format(buf, sizeof buf, "%3d  have %d", EC_Price(i), INV_Count(i));
        FN_Text(150, y + i * 9, buf, (byte)(i == shop_sel ? 0xdf : 0xd8));
    }
    S_Format(buf, sizeof buf, "coins %d", EC_Coins());
    FN_Centered(140, buf, 0x9f);
}

void UI_DrawBriefing(void)
{
    static const char *text =
        "the gloom hates light. keep your lamps burning through the night, "
        "mine ore and crystal, and trade with the caravans. drones will help. "
        "survive and complete your tasks.";

    FN_Centered(30, "lanternfall", 0x9f);
    FN_Wrapped(40, 60, 240, text, 0xdc);
    FN_Centered(150, "press ok", (byte)(0xd0 | (8 + (lf_tick >> 2 & 7))));
}

void UI_DrawGameOver(void)
{
    char buf[48];

    RD_Dither(0, 0, SCREEN_W, SCREEN_H, 0x01);
    FN_Centered(60, lf_gamestate == GS_VICTORY ? "dawn holds" : "the light goes out", 0x9f);
    S_Format(buf, sizeof buf, "score %d  rating %d", lf_score, ST_Rating());
    FN_Centered(80, buf, 0xdc);
    S_Format(buf, sizeof buf, "days %d  kills %d  achievements %d", lf_day + 1, ST_Get(STAT_KILLS), ST_Achievements());
    FN_Centered(90, buf, 0xdb);
    S_Format(buf, sizeof buf, "net worth %d  research %d", EC_NetWorth(), RS_Progress());
    FN_Centered(100, buf, 0xdb);
    {
        int s;

        for (s = 0; s < NUM_STATS; s += 2)
        {
            S_Format(buf, sizeof buf, "%s %d   %s %d", ST_Name(s), ST_Get(s), ST_Name(s + 1), ST_Get(s + 1));
            FN_Centered(116 + s * 4, buf, 0xd8);
        }
    }
}

void UI_Draw(void)
{
    switch (lf_gamestate)
    {
    case GS_TITLE:
    {
        char title[32];

        S_Copy(title, "lantern", sizeof title);
        S_Cat(title, "fall", sizeof title);
        S_Upper(title);
        FN_Centered(70, title, (byte)(0x90 | (10 + (lf_tick >> 3 & 3))));
    }
        FN_Centered(90, "a game of lamps and gloom", 0xd9);
        FN_Centered(130, "press ok", 0xdc);
        return;
    case GS_BRIEFING:
        UI_DrawBriefing();
        return;
    default:
        break;
    }
    UI_DrawHUD();
    if (lf_gamestate == GS_SHOP)
        UI_DrawShop();
    if (menu != MENU_NONE)
        UI_DrawMenu();
    if (lf_gamestate == GS_PAUSED && menu == MENU_NONE)
        RD_Dither(0, 0, SCREEN_W, VIEW_H, 0x01);
    if (menu == MENU_MAIN)
    {
        int q;

        LOG_Draw(4, 100, 8);
        if (LOG_Repeats() > 0)
            FN_Number(4, 150, LOG_Repeats(), 0xd8);
        for (q = 0; q < Q_Count(); q++)
            FN_Text(240, 40 + q * 7, Q_Text(q), (byte)(Q_Done(q) ? 0xc9 : 0xd8));
    }
    if (lf_gamestate == GS_GAMEOVER || lf_gamestate == GS_VICTORY)
        UI_DrawGameOver();
}
