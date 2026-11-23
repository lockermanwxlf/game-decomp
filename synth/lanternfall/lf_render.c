/*
 * lf_render.c - software renderer into the 320x200 8-bit framebuffer.
 *
 * The palette is 16 hue rows x 16 brightness steps, so darkening a colour
 * for lighting is just scaling its low nibble (L_Shade). Tiles are drawn
 * with stateless noise textures, entities as procedural shapes.
 */
#include "lf.h"

byte lf_screen[SCREEN_H][SCREEN_W];
byte lf_palette[256][3];
int lf_cam_x, lf_cam_y;

/* palette rows */
enum { C_GREY = 0x00, C_BROWN = 0x10, C_ROCK = 0x20, C_ORE = 0x30, C_CRYSTAL = 0x40, C_WATER = 0x50,
       C_MUD = 0x60, C_ROOTS = 0x70, C_WALL = 0x80, C_LAMP = 0x90, C_GLOOM = 0xa0, C_RED = 0xb0,
       C_GREEN = 0xc0, C_WHITE = 0xd0, C_UI = 0xe0, C_EMBER = 0xf0 };

static const int row_rgb[16][3] = {
    { 200, 200, 200 }, { 150, 110, 70 }, { 110, 115, 130 }, { 220, 140, 60 },
    { 90, 220, 230 },  { 50, 90, 200 },  { 90, 70, 50 },    { 70, 150, 60 },
    { 160, 150, 140 }, { 255, 220, 120 }, { 140, 60, 170 }, { 220, 50, 50 },
    { 80, 210, 90 },   { 250, 250, 240 }, { 60, 110, 180 },  { 255, 120, 30 }
};

static const byte tile_color[NUM_TILES] = {
    C_GREY, C_BROWN, C_ROCK, C_ORE, C_CRYSTAL, C_WATER, C_MUD, C_ROOTS, C_WALL, C_BROWN, C_BROWN, C_ROCK
};

void RD_BuildPalette(void)
{
    int r, s, k;

    for (r = 0; r < 16; r++)
        for (s = 0; s < 16; s++)
            for (k = 0; k < 3; k++)
                lf_palette[r * 16 + s][k] = (byte)(row_rgb[r][k] * (s + 1) / 16);
}

void RD_Init(void)
{
    RD_BuildPalette();
    RD_Clear(0);
    lf_cam_x = 0;
    lf_cam_y = 0;
}

void RD_Clear(byte color)
{
    M_Set(lf_screen, color, sizeof lf_screen);
}

void RD_Pixel(int x, int y, byte c)
{
    if (x < 0 || y < 0 || x >= SCREEN_W || y >= SCREEN_H)
        return;
    lf_screen[y][x] = c;
}

void RD_HLine(int x0, int x1, int y, byte c)
{
    int x;

    if (y < 0 || y >= SCREEN_H)
        return;
    if (x0 > x1)
    {
        x = x0;
        x0 = x1;
        x1 = x;
    }
    x0 = LF_MAX(0, x0);
    x1 = LF_MIN(SCREEN_W - 1, x1);
    for (x = x0; x <= x1; x++)
        lf_screen[y][x] = c;
}

void RD_VLine(int x, int y0, int y1, byte c)
{
    int y;

    if (x < 0 || x >= SCREEN_W)
        return;
    if (y0 > y1)
    {
        y = y0;
        y0 = y1;
        y1 = y;
    }
    y0 = LF_MAX(0, y0);
    y1 = LF_MIN(SCREEN_H - 1, y1);
    for (y = y0; y <= y1; y++)
        lf_screen[y][x] = c;
}

void RD_Line(int x0, int y0, int x1, int y1, byte c)
{
    int dx = LF_ABS(x1 - x0), dy = -LF_ABS(y1 - y0);
    int sx = x0 < x1 ? 1 : -1, sy = y0 < y1 ? 1 : -1;
    int err = dx + dy, e2, guard = 0;

    for (;;)
    {
        RD_Pixel(x0, y0, c);
        if ((x0 == x1 && y0 == y1) || ++guard > 2000)
            break;
        e2 = 2 * err;
        if (e2 >= dy)
        {
            err += dy;
            x0 += sx;
        }
        if (e2 <= dx)
        {
            err += dx;
            y0 += sy;
        }
    }
}

void RD_Rect(int x, int y, int w, int h, byte c)
{
    if (w <= 0 || h <= 0)
        return;
    RD_HLine(x, x + w - 1, y, c);
    RD_HLine(x, x + w - 1, y + h - 1, c);
    RD_VLine(x, y, y + h - 1, c);
    RD_VLine(x + w - 1, y, y + h - 1, c);
}

void RD_FillRect(int x, int y, int w, int h, byte c)
{
    int j;

    for (j = 0; j < h; j++)
        RD_HLine(x, x + w - 1, y + j, c);
}

/* midpoint circle */
void RD_Circle(int cx, int cy, int r, byte c)
{
    int x = r, y = 0, err = 1 - r;

    while (x >= y)
    {
        RD_Pixel(cx + x, cy + y, c);
        RD_Pixel(cx + y, cy + x, c);
        RD_Pixel(cx - y, cy + x, c);
        RD_Pixel(cx - x, cy + y, c);
        RD_Pixel(cx - x, cy - y, c);
        RD_Pixel(cx - y, cy - x, c);
        RD_Pixel(cx + y, cy - x, c);
        RD_Pixel(cx + x, cy - y, c);
        y++;
        if (err < 0)
            err += 2 * y + 1;
        else
        {
            x--;
            err += 2 * (y - x) + 1;
        }
    }
}

void RD_FillCircle(int cx, int cy, int r, byte c)
{
    int y, w;

    for (y = -r; y <= r; y++)
    {
        w = F_ISqrt((uint32)(r * r - y * y));
        RD_HLine(cx - w, cx + w, cy + y, c);
    }
}

/* checkerboard darkening, used for fog and the pause screen */
void RD_Dither(int x, int y, int w, int h, byte c)
{
    int i, j;

    for (j = y; j < y + h; j++)
        for (i = x + ((j ^ lf_tick) & 1); i < x + w; i += 2)
            RD_Pixel(i, j, c);
}

int RD_WorldToScreen(fixed wx, fixed wy, int *sx, int *sy)
{
    *sx = FIX2INT(wx * TILE_PX) - lf_cam_x;
    *sy = FIX2INT(wy * TILE_PX) - lf_cam_y;
    return *sx >= -16 && *sy >= -16 && *sx < SCREEN_W + 16 && *sy < VIEW_H + 16;
}

void RD_UpdateCamera(void)
{
    entity_t *p = E_Get(lf_player);
    int want_x, want_y;

    if (p == NULL)
        return;
    want_x = FIX2INT(p->x * TILE_PX) - SCREEN_W / 2;
    want_y = FIX2INT(p->y * TILE_PX) - VIEW_H / 2;
    /* ease toward the player */
    lf_cam_x = FIX2INT(F_Lerp(INT2FIX(lf_cam_x), INT2FIX(want_x), FRACUNIT / 4));
    lf_cam_y = FIX2INT(F_Lerp(INT2FIX(lf_cam_y), INT2FIX(want_y), FRACUNIT / 4));
    lf_cam_x = LF_MAX(0, LF_MIN(MAP_W * TILE_PX - SCREEN_W, lf_cam_x));
    lf_cam_y = LF_MAX(0, LF_MIN(MAP_H * TILE_PX - VIEW_H, lf_cam_y));
}

static int tile_light(int tx, int ty)
{
    int l = L_At(tx, ty), a = L_Ambient();

    return l > a ? l : a;
}

void RD_Tile(int tx, int ty, int sx, int sy)
{
    const tile_t *t = MAP_Tile(tx, ty);
    int x, y, light, n, base, shade;
    byte c;

    if (!(t->flags & TF_EXPLORED))
    {
        RD_FillRect(sx, sy, TILE_PX, TILE_PX, 0);
        return;
    }
    light = tile_light(tx, ty);
    base = tile_color[t->type];
    for (y = 0; y < TILE_PX; y++)
    {
        if (sy + y < 0 || sy + y >= VIEW_H)
            continue;
        for (x = 0; x < TILE_PX; x++)
        {
            if (sx + x < 0 || sx + x >= SCREEN_W)
                continue;
            n = R_Noise2(tx * TILE_PX + x, ty * TILE_PX + y, t->type);
            shade = 6 + (n >> 6);
            switch (t->type)
            {
            case TILE_ORE:
                if (n > 200)
                    base = C_ORE;
                else
                    base = C_ROCK;
                break;
            case TILE_CRYSTAL:
                base = ((x + y) & 3) == 0 || n > 220 ? C_CRYSTAL : C_ROCK;
                break;
            case TILE_WATER:
                shade = 5 + ((n + lf_tick * 2 + y * 8) >> 6 & 3);
                break;
            case TILE_ROOTS:
                base = n > 150 ? C_ROOTS : C_BROWN;
                break;
            case TILE_WALL:
                base = C_WALL;
                shade = (y % 8 == 0 || (x + (y / 8) * 8) % 16 == 0) ? 4 : 10;
                break;
            case TILE_BRIDGE:
                shade = (y % 4 == 0) ? 4 : 9;
                break;
            case TILE_RUBBLE:
                base = n > 128 ? C_ROCK : C_BROWN;
                break;
            default:
                base = tile_color[t->type];
                break;
            }
            if (t->flags & TF_SCORCHED)
                shade = shade * 2 / 3;
            c = (byte)(base | LF_MIN(15, shade));
            lf_screen[sy + y][sx + x] = (byte)L_Shade(c, light);
        }
    }
}

void RD_World(void)
{
    int tx0 = lf_cam_x / TILE_PX, ty0 = lf_cam_y / TILE_PX;
    int tx, ty;

    for (ty = ty0; ty <= ty0 + VIEW_H / TILE_PX + 1; ty++)
        for (tx = tx0; tx <= tx0 + SCREEN_W / TILE_PX + 1; tx++)
            RD_Tile(tx, ty, tx * TILE_PX - lf_cam_x, ty * TILE_PX - lf_cam_y);
}

static byte lit(byte c, fixed x, fixed y)
{
    return (byte)L_Shade(c, tile_light(FIX2INT(x), FIX2INT(y)) + 3);
}

/*
 * Procedural sprites: each kind is a few shapes. `tint` replaces the main
 * colour row when non-zero; `frame` animates.
 */
void RD_Sprite(int sprite, int sx, int sy, int frame, int tint)
{
    int main = tint ? tint : C_WHITE | 12, eye, k;

    switch (sprite)
    {
    case 1:                                   /* player: body + lantern */
        RD_FillCircle(sx, sy, 5, (byte)(tint ? tint : C_BROWN | 11));
        RD_FillCircle(sx, sy - 2, 3, (byte)(C_WHITE | 11));
        RD_FillCircle(sx + 5, sy + 2, 2, (byte)(C_LAMP | (12 + (frame & 3))));
        break;
    case 2:                                   /* drone: box + spinning rotor */
        RD_FillRect(sx - 3, sy - 3, 7, 7, (byte)(tint ? tint : C_UI | 10));
        k = frame & 3;
        RD_Line(sx - 5 + k, sy - 5, sx + 5 - k, sy - 5, (byte)(C_GREY | 13));
        break;
    case 3:                                   /* gloomling: blob with eyes */
        RD_FillCircle(sx, sy, 4 + ((frame >> 3) & 1), (byte)(tint ? tint : C_GLOOM | 7));
        eye = (byte)(C_RED | 14);
        RD_Pixel(sx - 2, sy - 1, (byte)eye);
        RD_Pixel(sx + 2, sy - 1, (byte)eye);
        break;
    case 4:                                   /* brute: big blob, horns */
        RD_FillCircle(sx, sy, 8, (byte)(tint ? tint : C_GLOOM | 5));
        RD_Line(sx - 6, sy - 6, sx - 9, sy - 11, (byte)(C_GREY | 12));
        RD_Line(sx + 6, sy - 6, sx + 9, sy - 11, (byte)(C_GREY | 12));
        RD_Pixel(sx - 3, sy - 2, (byte)(C_RED | 15));
        RD_Pixel(sx + 3, sy - 2, (byte)(C_RED | 15));
        break;
    case 5:                                   /* wisp: flickering diamond */
        k = 2 + (frame & 1);
        RD_Line(sx, sy - k * 2, sx + k, sy, (byte)main);
        RD_Line(sx + k, sy, sx, sy + k * 2, (byte)main);
        RD_Line(sx, sy + k * 2, sx - k, sy, (byte)main);
        RD_Line(sx - k, sy, sx, sy - k * 2, (byte)main);
        break;
    case 6:                                   /* caravan: cart + wheels */
        RD_FillRect(sx - 7, sy - 5, 14, 8, (byte)(tint ? tint : C_BROWN | 9));
        RD_Circle(sx - 4, sy + 4, 2, (byte)(C_GREY | 8));
        RD_Circle(sx + 4, sy + 4, 2, (byte)(C_GREY | 8));
        break;
    case 7:                                   /* bolt */
        RD_FillCircle(sx, sy, 1, (byte)(C_LAMP | 15));
        break;
    case 8:                                   /* spore */
        RD_Pixel(sx, sy, (byte)(C_GLOOM | 13));
        RD_Pixel(sx + 1, sy, (byte)(C_GLOOM | 9));
        break;
    case 9:                                   /* pickup */
        RD_FillRect(sx - 2, sy - 2, 4, 4, (byte)(tint ? tint : C_ORE | 13));
        break;
    case 10:                                  /* moth: flapping wings */
        k = (frame >> 1) & 1;
        RD_Line(sx, sy, sx - 3, sy - 2 + k * 3, (byte)(C_WHITE | 9));
        RD_Line(sx, sy, sx + 3, sy - 2 + k * 3, (byte)(C_WHITE | 9));
        break;
    default:
        RD_Pixel(sx, sy, (byte)main);
        break;
    }
}

void RD_Entities(void)
{
    int i, sx, sy, tint;

    for (i = 0; i < lf_num_ents; i++)
    {
        entity_t *e = &lf_ents[i];

        if (!(e->flags & EF_ACTIVE))
            continue;
        if (!(MAP_Tile(E_TileX(e), E_TileY(e))->flags & TF_EXPLORED))
            continue;
        if (!RD_WorldToScreen(e->x, e->y, &sx, &sy))
            continue;
        tint = 0;
        if (e->state == ES_DEAD)
            tint = C_GREY | (e->timer & 7);
        else if (e->kind == EK_PICKUP)
            tint = e->carry_item == IT_CRYSTAL ? C_CRYSTAL | 13 : e->carry_item == IT_OIL ? C_MUD | 14 : 0;
        else if (e->state == ES_STUNNED)
            tint = C_WHITE | 8;
        else if (e->team == 1 && e->kind != EK_SPORE)
            tint = lit((byte)(C_GLOOM | 9), e->x, e->y);
        RD_Sprite(lf_ekind_info[e->kind].sprite, sx, sy, e->anim, tint);
        /* health bar for hurt creatures */
        if (e->health < e->maxhealth && e->state != ES_DEAD && e->maxhealth > 1)
            UI_DrawBar(sx - 6, sy - 10, 12, e->health, e->maxhealth, (byte)(C_RED | 12));
        if (e->flags & EF_CARRYING)
            RD_Pixel(sx, sy - 6, (byte)(C_ORE | 15));
    }
}

void RD_Buildings(void)
{
    int i, sx, sy;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *b = &lf_buildings[i];
        byte c;

        if (!b->active)
            continue;
        sx = b->tx * TILE_PX - lf_cam_x;
        sy = b->ty * TILE_PX - lf_cam_y;
        if (sx < -TILE_PX || sy < -TILE_PX || sx >= SCREEN_W || sy >= VIEW_H)
            continue;
        if (b->progress < 100)
        {
            /* scaffolding: outline rising with progress */
            RD_Rect(sx + 1, sy + 1, TILE_PX - 2, TILE_PX - 2, (byte)(C_BROWN | 8));
            RD_FillRect(sx + 2, sy + TILE_PX - 2 - b->progress * (TILE_PX - 4) / 100, TILE_PX - 4,
                        b->progress * (TILE_PX - 4) / 100, (byte)(C_BROWN | 6));
            continue;
        }
        switch (b->kind)
        {
        case BK_LAMP:
            RD_VLine(sx + 8, sy + 4, sy + 15, (byte)(C_GREY | 9));
            c = (byte)((b->fuel > 0 || b->powered) ? C_LAMP | 15 : C_GREY | 5);
            RD_FillCircle(sx + 8, sy + 4, 3, c);
            break;
        case BK_GENERATOR:
            RD_FillRect(sx + 2, sy + 4, 12, 10, (byte)(C_RED | 7));
            RD_FillCircle(sx + 8, sy + 9, 3, (byte)(b->fuel > 0 ? C_EMBER | 14 : C_GREY | 6));
            break;
        case BK_TURRET:
            RD_FillCircle(sx + 8, sy + 9, 5, (byte)(C_GREY | 9));
            RD_Line(sx + 8, sy + 9, sx + 8 + FIX2INT(F_Cos(lf_tick * 4) * 6),
                    sy + 9 + FIX2INT(F_Sin(lf_tick * 4) * 6), (byte)(C_GREY | 13));
            break;
        case BK_STORAGE:
            RD_FillRect(sx + 1, sy + 3, 14, 12, (byte)(C_BROWN | 9));
            RD_Line(sx + 1, sy + 3, sx + 14, sy + 14, (byte)(C_BROWN | 5));
            break;
        case BK_WORKSHOP:
            RD_FillRect(sx + 1, sy + 5, 14, 10, (byte)(C_UI | 8));
            RD_FillRect(sx + 5, sy + 1, 6, 4, (byte)(C_UI | 6));
            break;
        case BK_BEACON:
            RD_FillRect(sx + 6, sy + 2, 4, 13, (byte)(C_CRYSTAL | 9));
            RD_FillCircle(sx + 8, sy + 2, 2 + (lf_tick >> 3 & 1), (byte)(C_CRYSTAL | 15));
            break;
        case BK_FARM:
            for (c = 0; c < 4; c++)
                RD_HLine(sx + 2, sx + 13, sy + 3 + c * 3, (byte)(C_GREEN | (6 + b->timer * 8 / 400)));
            break;
        case BK_PYLON:
            RD_Line(sx + 8, sy + 2, sx + 3, sy + 15, (byte)(C_GREY | 10));
            RD_Line(sx + 8, sy + 2, sx + 13, sy + 15, (byte)(C_GREY | 10));
            if (b->network >= 0)
                RD_Pixel(sx + 8, sy + 2, (byte)(C_LAMP | 15));
            break;
        default:
            break;
        }
        if (b->hp < b->maxhp)
            UI_DrawBar(sx + 2, sy - 2, 12, b->hp, b->maxhp, (byte)(C_GREEN | 12));
    }
}

/* power links between network nodes */
static void draw_links(void)
{
    int i, j;

    for (i = 0; i < lf_num_buildings; i++)
    {
        building_t *a = &lf_buildings[i];

        if (!a->active || a->kind != BK_PYLON || a->network < 0)
            continue;
        for (j = 0; j < lf_num_buildings; j++)
        {
            building_t *b = &lf_buildings[j];

            if (j == i || !b->active || !PW_Connected(i, j))
                continue;
            if (LF_MAX(LF_ABS(a->tx - b->tx), LF_ABS(a->ty - b->ty)) > 4)
                continue;
            RD_Line(a->tx * TILE_PX + 8 - lf_cam_x, a->ty * TILE_PX + 2 - lf_cam_y,
                    b->tx * TILE_PX + 8 - lf_cam_x, b->ty * TILE_PX + 4 - lf_cam_y,
                    (byte)(C_LAMP | (8 + ((lf_tick + i) & 3))));
        }
    }
}

void RD_Minimap(int x0, int y0)
{
    int x, y;
    byte c;
    entity_t *p = E_Get(lf_player);

    for (y = 0; y < MAP_H / 2; y++)
        for (x = 0; x < MAP_W / 2; x++)
        {
            const tile_t *t = &lf_map[y * 2][x * 2];

            if (!(t->flags & TF_EXPLORED))
                c = 0;
            else if (t->building >= 0)
                c = C_LAMP | 12;
            else if (t->flags & TF_SOLID)
                c = C_ROCK | 5;
            else if (t->type == TILE_WATER)
                c = C_WATER | 8;
            else
                c = (byte)(C_BROWN | (4 + t->light / 3));
            RD_Pixel(x0 + x, y0 + y, c);
        }
    if (p != NULL)
        RD_Pixel(x0 + E_TileX(p) / 2, y0 + E_TileY(p) / 2, C_WHITE | 15);
}

/* darkness vignette at night and screen flash during thunder */
void RD_Lighting(void)
{
    int y, x;

    if (!L_IsNight())
        return;
    for (y = 0; y < VIEW_H; y += 1)
        for (x = 0; x < SCREEN_W; x += 1)
        {
            int edge = LF_MIN(LF_MIN(x, SCREEN_W - 1 - x), LF_MIN(y, VIEW_H - 1 - y));

            if (edge < 12 && ((x + y) & 1))
                lf_screen[y][x] = (byte)L_Shade(lf_screen[y][x], edge);
        }
}

void RD_WeatherOverlay(void)
{
    switch (W_Kind())
    {
    case WX_FOG:
        RD_Dither(0, 0, SCREEN_W, VIEW_H, (byte)(C_GREY | (3 + W_Intensity() / 3)));
        break;
    case WX_STORM:
        if (R_Noise2(lf_tick, 0, 99) < 3)
            RD_FillRect(0, 0, SCREEN_W, VIEW_H, C_WHITE | 15);
        break;
    default:
        break;
    }
}

/* turret ranges are outlined at night */
static void draw_turret_ranges(void)
{
    int i;

    if (!L_IsNight())
        return;
    for (i = 0; i < lf_num_buildings; i++)
        if (lf_buildings[i].active && lf_buildings[i].kind == BK_TURRET && PW_IsPowered(i))
            RD_Circle(lf_buildings[i].tx * TILE_PX + 8 - lf_cam_x, lf_buildings[i].ty * TILE_PX + 8 - lf_cam_y,
                      (5 + lf_buildings[i].level) * TILE_PX, (byte)0xb4);
}

void RD_Frame(void)
{
    int cam_x, cam_y;

    RD_Clear(0);
    if (lf_gamestate == GS_TITLE || lf_gamestate == GS_BRIEFING)
    {
        UI_Draw();
        return;
    }
    RD_UpdateCamera();
    /* shake moves the world but not the HUD */
    cam_x = lf_cam_x;
    cam_y = lf_cam_y;
    FX_ApplyCamera(&lf_cam_x, &lf_cam_y);
    RD_World();
    RD_Buildings();
    draw_links();
    draw_turret_ranges();
    RD_Entities();
    PT_Draw();
    RD_WeatherOverlay();
    RD_Lighting();
    FX_Draw();
    lf_cam_x = cam_x;
    lf_cam_y = cam_y;
    UI_Draw();
}
