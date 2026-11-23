/*
 * lf_items.c - item table, inventory, crafting recipes, dropped pickups.
 */
#include "lf.h"

slot_t lf_inventory[INV_SLOTS];
int lf_inv_selected;

static const char *const item_names[NUM_ITEMS] = {
    "nothing", "ore", "crystal", "oil", "wick", "glass", "lamp kit",
    "bolts", "medkit", "food", "plank", "gear"
};
static const int item_value[NUM_ITEMS] = { 0, 4, 15, 6, 3, 8, 40, 2, 25, 5, 3, 30 };
static const int item_weight[NUM_ITEMS] = { 0, 3, 2, 2, 1, 2, 6, 1, 1, 1, 4, 3 };

typedef struct {
    const char *name;
    int out_item, out_count;
    int in_item[3], in_count[3];
} recipe_t;

static const recipe_t recipes[] = {
    { "glass",    IT_GLASS,    1, { IT_CRYSTAL, IT_NONE, IT_NONE }, { 1, 0, 0 } },
    { "wick",     IT_WICK,     2, { IT_FOOD, IT_NONE, IT_NONE },    { 1, 0, 0 } },
    { "lamp kit", IT_LAMP_KIT, 1, { IT_GLASS, IT_WICK, IT_ORE },    { 1, 1, 3 } },
    { "bolts",    IT_BOLTS,    6, { IT_ORE, IT_NONE, IT_NONE },     { 1, 0, 0 } },
    { "gear",     IT_GEAR,     1, { IT_ORE, IT_CRYSTAL, IT_NONE },  { 4, 1, 0 } },
    { "plank",    IT_PLANK,    2, { IT_FOOD, IT_ORE, IT_NONE },     { 1, 1, 0 } },
    { "medkit",   IT_MEDKIT,   1, { IT_FOOD, IT_CRYSTAL, IT_NONE }, { 2, 1, 0 } },
};
#define NUM_RECIPES ((int)(sizeof recipes / sizeof recipes[0]))

const char *IT_Name(int item)
{
    if (item < 0 || item >= NUM_ITEMS)
        return "?";
    return item_names[item];
}

int IT_Value(int item)
{
    if (item < 0 || item >= NUM_ITEMS)
        return 0;
    return item_value[item];
}

void INV_Clear(void)
{
    int i;

    for (i = 0; i < INV_SLOTS; i++)
    {
        lf_inventory[i].item = IT_NONE;
        lf_inventory[i].count = 0;
    }
    lf_inv_selected = 0;
}

int INV_Count(int item)
{
    int i, n = 0;

    for (i = 0; i < INV_SLOTS; i++)
        if (lf_inventory[i].item == item)
            n += lf_inventory[i].count;
    return n;
}

int INV_FreeSlots(void)
{
    int i, n = 0;

    for (i = 0; i < INV_SLOTS; i++)
        if (lf_inventory[i].item == IT_NONE)
            n++;
    return n;
}

/* all-or-nothing: returns 0 and changes nothing if the items do not fit */
int INV_Add(int item, int count)
{
    int i, room = 0, left = count;

    if (item <= IT_NONE || item >= NUM_ITEMS || count <= 0)
        return 0;
    for (i = 0; i < INV_SLOTS; i++)
    {
        if (lf_inventory[i].item == item)
            room += MAX_STACK - lf_inventory[i].count;
        else if (lf_inventory[i].item == IT_NONE)
            room += MAX_STACK;
    }
    if (room < count)
        return 0;
    for (i = 0; i < INV_SLOTS && left > 0; i++)
        if (lf_inventory[i].item == item)
        {
            int put = LF_MIN(left, MAX_STACK - lf_inventory[i].count);

            lf_inventory[i].count += put;
            left -= put;
        }
    for (i = 0; i < INV_SLOTS && left > 0; i++)
        if (lf_inventory[i].item == IT_NONE)
        {
            int put = LF_MIN(left, MAX_STACK);

            lf_inventory[i].item = item;
            lf_inventory[i].count = put;
            left -= put;
        }
    return 1;
}

/* all-or-nothing removal, taking from the last slots first */
int INV_Remove(int item, int count)
{
    int i;

    if (count <= 0)
        return 1;
    if (INV_Count(item) < count)
        return 0;
    for (i = INV_SLOTS - 1; i >= 0 && count > 0; i--)
    {
        if (lf_inventory[i].item != item)
            continue;
        if (lf_inventory[i].count > count)
        {
            lf_inventory[i].count -= count;
            count = 0;
        }
        else
        {
            count -= lf_inventory[i].count;
            lf_inventory[i].item = IT_NONE;
            lf_inventory[i].count = 0;
        }
    }
    return 1;
}

/* insertion sort by item id, empty slots last */
void INV_Sort(void)
{
    int i, j;
    slot_t t;

    for (i = 1; i < INV_SLOTS; i++)
    {
        t = lf_inventory[i];
        j = i - 1;
        while (j >= 0)
        {
            int a = lf_inventory[j].item ? lf_inventory[j].item : 1000;
            int b = t.item ? t.item : 1000;

            if (a <= b)
                break;
            lf_inventory[j + 1] = lf_inventory[j];
            j--;
        }
        lf_inventory[j + 1] = t;
    }
}

int INV_Merge(void)
{
    int i, j, merged = 0;

    for (i = 0; i < INV_SLOTS; i++)
        for (j = i + 1; j < INV_SLOTS; j++)
        {
            int put;

            if (lf_inventory[i].item == IT_NONE || lf_inventory[j].item != lf_inventory[i].item)
                continue;
            put = LF_MIN(lf_inventory[j].count, MAX_STACK - lf_inventory[i].count);
            lf_inventory[i].count += put;
            lf_inventory[j].count -= put;
            if (lf_inventory[j].count == 0)
                lf_inventory[j].item = IT_NONE;
            merged += put;
        }
    return merged;
}

int INV_SelectNext(int dir)
{
    int i, s = lf_inv_selected;

    for (i = 0; i < INV_SLOTS; i++)
    {
        s = (s + dir + INV_SLOTS) % INV_SLOTS;
        if (lf_inventory[s].item != IT_NONE)
            break;
    }
    lf_inv_selected = s;
    return s;
}

int INV_Weight(void)
{
    int i, w = 0;

    for (i = 0; i < INV_SLOTS; i++)
        w += item_weight[lf_inventory[i].item] * lf_inventory[i].count;
    return w;
}

int INV_Encode(int *out, int max)
{
    int i, n = 0;

    for (i = 0; i < INV_SLOTS && n + 1 < max; i++)
    {
        out[n++] = lf_inventory[i].item;
        out[n++] = lf_inventory[i].count;
    }
    if (n < max)
        out[n++] = lf_inv_selected;
    return n;
}

void INV_Decode(const int *in, int n)
{
    int i;

    INV_Clear();
    for (i = 0; i < INV_SLOTS && 2 * i + 1 < n; i++)
    {
        int item = in[2 * i], count = in[2 * i + 1];

        if (item > IT_NONE && item < NUM_ITEMS && count > 0 && count <= MAX_STACK)
        {
            lf_inventory[i].item = item;
            lf_inventory[i].count = count;
        }
    }
    if (n > 2 * INV_SLOTS)
        lf_inv_selected = in[2 * INV_SLOTS] % INV_SLOTS;
}

int CRAFT_Count(void)
{
    return NUM_RECIPES;
}

const char *CRAFT_Name(int recipe)
{
    if (recipe < 0 || recipe >= NUM_RECIPES)
        return "?";
    return recipes[recipe].name;
}

int CRAFT_Can(int recipe)
{
    int k;

    if (recipe < 0 || recipe >= NUM_RECIPES)
        return 0;
    for (k = 0; k < 3; k++)
        if (recipes[recipe].in_item[k] != IT_NONE
            && INV_Count(recipes[recipe].in_item[k]) < recipes[recipe].in_count[k])
            return 0;
    return 1;
}

int CRAFT_Do(int recipe)
{
    int k;
    const recipe_t *r;

    if (!CRAFT_Can(recipe))
        return 0;
    r = &recipes[recipe];
    for (k = 0; k < 3; k++)
        if (r->in_item[k] != IT_NONE)
            INV_Remove(r->in_item[k], r->in_count[k]);
    if (!INV_Add(r->out_item, r->out_count))
    {
        /* no room: give the ingredients back */
        for (k = 0; k < 3; k++)
            if (r->in_item[k] != IT_NONE)
                INV_Add(r->in_item[k], r->in_count[k]);
        return 0;
    }
    ST_Event(STAT_CRAFTED, 1);
    UI_Message(r->name, 30);
    return 1;
}

/* the craftable recipe whose output is worth the most more than its inputs */
int CRAFT_Best(void)
{
    int i, k, best = -1, best_gain = -1000;

    for (i = 0; i < NUM_RECIPES; i++)
    {
        int gain;

        if (!CRAFT_Can(i))
            continue;
        gain = item_value[recipes[i].out_item] * recipes[i].out_count;
        for (k = 0; k < 3; k++)
            gain -= item_value[recipes[i].in_item[k]] * recipes[i].in_count[k];
        /* lamp kits are always wanted while it is dark */
        if (recipes[i].out_item == IT_LAMP_KIT && L_IsNight())
            gain += 50;
        if (gain > best_gain)
        {
            best_gain = gain;
            best = i;
        }
    }
    return best;
}

int IT_DropAt(int item, int count, fixed x, fixed y)
{
    int id;

    if (item <= IT_NONE || count <= 0)
        return -1;
    x += R_Range(-FRACUNIT / 4, FRACUNIT / 4);
    y += R_Range(-FRACUNIT / 4, FRACUNIT / 4);
    id = E_Spawn(EK_PICKUP, x, y);
    if (id < 0)
        return -1;
    lf_ents[id].carry_item = item;
    lf_ents[id].carry_count = count;
    return id;
}
