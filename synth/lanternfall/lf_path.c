/*
 * lf_path.c - A* over the tile grid with a binary heap, 8-way movement
 * without corner cutting, plus a Dijkstra flow field toward one goal that
 * every gloom creature shares at night.
 */
#include "lf.h"

#define NODES (MAP_W * MAP_H)
#define INF 0x3fffffff

static int g_cost[NODES];
static int parent[NODES];
static byte closed[NODES];
static int heap[NODES];
static int heap_f[NODES];
static int heap_n;
static int expanded;

static int flow[NODES];

static const int dir_x[8] = { 1, -1, 0, 0, 1, 1, -1, -1 };
static const int dir_y[8] = { 0, 0, 1, -1, 1, -1, 1, -1 };

static void heap_push(int node, int f)
{
    int i = heap_n++, p;

    heap[i] = node;
    heap_f[i] = f;
    while (i > 0)
    {
        p = (i - 1) / 2;
        /* ties broken by node index so the order never depends on history */
        if (heap_f[p] < heap_f[i] || (heap_f[p] == heap_f[i] && heap[p] <= heap[i]))
            break;
        {
            int tn = heap[p], tf = heap_f[p];

            heap[p] = heap[i];
            heap_f[p] = heap_f[i];
            heap[i] = tn;
            heap_f[i] = tf;
        }
        i = p;
    }
}

static int heap_pop(void)
{
    int top = heap[0], i = 0, l, r, m;

    heap_n--;
    heap[0] = heap[heap_n];
    heap_f[0] = heap_f[heap_n];
    for (;;)
    {
        l = 2 * i + 1;
        r = l + 1;
        m = i;
        if (l < heap_n && (heap_f[l] < heap_f[m] || (heap_f[l] == heap_f[m] && heap[l] < heap[m])))
            m = l;
        if (r < heap_n && (heap_f[r] < heap_f[m] || (heap_f[r] == heap_f[m] && heap[r] < heap[m])))
            m = r;
        if (m == i)
            break;
        {
            int tn = heap[m], tf = heap_f[m];

            heap[m] = heap[i];
            heap_f[m] = heap_f[i];
            heap[i] = tn;
            heap_f[i] = tf;
        }
        i = m;
    }
    return top;
}

/* octile distance in cost units (10 straight, 14 diagonal) */
int PATH_Heuristic(int x0, int y0, int x1, int y1)
{
    int dx = LF_ABS(x1 - x0), dy = LF_ABS(y1 - y0);

    if (dx > dy)
        return 10 * dx + 4 * dy;
    return 10 * dy + 4 * dx;
}

static int step_ok(int x, int y, int k, int flying)
{
    int nx = x + dir_x[k], ny = y + dir_y[k];

    if (!MAP_Walkable(nx, ny, flying))
        return 0;
    if (k >= 4 && !flying)
    {
        /* no squeezing diagonally between two solid tiles */
        if (!MAP_Walkable(x + dir_x[k], y, 0) || !MAP_Walkable(x, y + dir_y[k], 0))
            return 0;
    }
    return 1;
}

/*
 * Returns the path length written to `out` (start excluded, goal included),
 * 0 if already there, -1 if unreachable or the search budget ran out.
 */
int PATH_Find(int sx, int sy, int gx, int gy, int flying, short *out, int max)
{
    int start, goal, cur, cx, cy, k, nx, ny, n, ng, len, i, budget = 20000;
    static short rev[NODES];

    if (!MAP_InBounds(sx, sy) || !MAP_InBounds(gx, gy))
        return -1;
    if (sx == gx && sy == gy)
        return 0;
    if (!MAP_Walkable(gx, gy, flying))
        return -1;

    for (i = 0; i < NODES; i++)
    {
        g_cost[i] = INF;
        closed[i] = 0;
    }
    start = MAP_Index(sx, sy);
    goal = MAP_Index(gx, gy);
    heap_n = 0;
    g_cost[start] = 0;
    parent[start] = -1;
    heap_push(start, PATH_Heuristic(sx, sy, gx, gy));

    while (heap_n > 0)
    {
        cur = heap_pop();
        if (closed[cur])
            continue;
        closed[cur] = 1;
        expanded++;             /* lifetime statistic */
        if (cur == goal)
            break;
        if (--budget <= 0)      /* per-search limit */
            return -1;
        MAP_FromIndex(cur, &cx, &cy);
        for (k = 0; k < 8; k++)
        {
            if (!step_ok(cx, cy, k, flying))
                continue;
            nx = cx + dir_x[k];
            ny = cy + dir_y[k];
            n = MAP_Index(nx, ny);
            if (closed[n])
                continue;
            ng = g_cost[cur] + (flying ? 10 : MAP_MoveCost(nx, ny)) * (k >= 4 ? 14 : 10) / 10;
            if (ng < g_cost[n])
            {
                g_cost[n] = ng;
                parent[n] = cur;
                heap_push(n, ng + PATH_Heuristic(nx, ny, gx, gy));
            }
        }
    }
    if (g_cost[goal] == INF)
        return -1;

    /* walk back from the goal; rev[] is goal-first */
    n = 0;
    for (cur = goal; cur != start && n < NODES; cur = parent[cur])
        rev[n++] = (short)cur;
    /* keep the first `max` steps from the start; the caller re-paths later */
    len = n < max ? n : max;
    for (i = 0; i < len; i++)
        out[i] = rev[n - 1 - i];
    return len;
}

/* drop waypoints that can be skipped with a clear straight line */
int PATH_Smooth(short *path, int len, int flying)
{
    int i, j = 0, ax, ay, bx, by;

    if (len <= 2 || flying)
        return len;
    for (i = 1; i < len; i++)
    {
        MAP_FromIndex(path[j], &ax, &ay);
        MAP_FromIndex(path[i], &bx, &by);
        if (i + 1 < len)
        {
            int cx, cy;

            MAP_FromIndex(path[i + 1], &cx, &cy);
            if (MAP_LineOfSight(ax, ay, cx, cy) && MAP_MoveCost(bx, by) <= 10)
                continue;
        }
        path[++j] = path[i];
    }
    return j + 1;
}

/* Dijkstra from the goal over walkable tiles; flow[] holds the distance */
void PATH_BuildFlowField(int gx, int gy)
{
    int i, cur, cx, cy, k, nx, ny, n, nd;

    for (i = 0; i < NODES; i++)
        flow[i] = INF;
    if (!MAP_InBounds(gx, gy))
        return;
    heap_n = 0;
    flow[MAP_Index(gx, gy)] = 0;
    heap_push(MAP_Index(gx, gy), 0);
    while (heap_n > 0)
    {
        int f = heap_f[0];

        cur = heap_pop();
        if (f > flow[cur])
            continue;
        MAP_FromIndex(cur, &cx, &cy);
        for (k = 0; k < 4; k++)
        {
            nx = cx + dir_x[k];
            ny = cy + dir_y[k];
            if (!MAP_Walkable(nx, ny, 0))
                continue;
            n = MAP_Index(nx, ny);
            nd = flow[cur] + MAP_MoveCost(nx, ny);
            if (nd < flow[n])
            {
                flow[n] = nd;
                heap_push(n, nd);
            }
        }
    }
}

int PATH_FlowDist(int x, int y)
{
    if (!MAP_InBounds(x, y))
        return INF;
    return flow[MAP_Index(x, y)];
}

/* direction of steepest descent; returns 0 if at a minimum or unreachable */
int PATH_FlowDir(int x, int y, int *dx, int *dy)
{
    int k, best = PATH_FlowDist(x, y), d;

    *dx = 0;
    *dy = 0;
    if (best >= INF)
        return 0;
    for (k = 0; k < 4; k++)
    {
        d = PATH_FlowDist(x + dir_x[k], y + dir_y[k]);
        if (d < best)
        {
            best = d;
            *dx = dir_x[k];
            *dy = dir_y[k];
        }
    }
    return *dx != 0 || *dy != 0;
}

int PATH_Reachable(int sx, int sy, int gx, int gy)
{
    if (!MAP_InBounds(sx, sy) || !MAP_InBounds(gx, gy))
        return 0;
    if (lf_map[sy][sx].region == 0)
        return 0;
    return lf_map[sy][sx].region == lf_map[gy][gx].region;
}

void PATH_ResetStats(void)
{
    expanded = 0;
}

int PATH_Expanded(void)
{
    return expanded;
}
