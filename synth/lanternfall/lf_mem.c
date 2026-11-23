/*
 * lf_mem.c - a small zone allocator over one static arena. Blocks carry a tag
 * so a whole level's allocations can be dropped at once. Block headers live in
 * a separate table (no pointers inside the arena) so nothing about addresses
 * ever leaks into game behaviour.
 */
#include "lf.h"

#define ARENA_SIZE (256 * 1024)
#define MAX_BLOCKS 512
#define ALIGN 8

typedef struct {
    int offset;
    int size;
    int tag;         /* 0 = free */
    int next;        /* index of the next block by address, -1 = end */
} memblock_t;

static byte arena[ARENA_SIZE];
static memblock_t blocks[MAX_BLOCKS];
static int num_blocks;
static int first_block;

static int new_block_slot(void)
{
    int i;

    for (i = 0; i < num_blocks; i++)
        if (blocks[i].size == 0)
            return i;
    if (num_blocks >= MAX_BLOCKS)
        return -1;
    return num_blocks++;
}

void M_Init(void)
{
    num_blocks = 1;
    first_block = 0;
    blocks[0].offset = 0;
    blocks[0].size = ARENA_SIZE;
    blocks[0].tag = 0;
    blocks[0].next = -1;
}

static void merge_free(void)
{
    int b, n;

    for (b = first_block; b != -1; b = blocks[b].next)
    {
        while (blocks[b].tag == 0 && (n = blocks[b].next) != -1 && blocks[n].tag == 0)
        {
            blocks[b].size += blocks[n].size;
            blocks[b].next = blocks[n].next;
            blocks[n].size = 0;
            blocks[n].tag = 0;
        }
    }
}

void *M_Alloc(int size, int tag)
{
    int b, best = -1, rest;

    if (size <= 0 || tag == 0)
        return NULL;
    size = (size + ALIGN - 1) & ~(ALIGN - 1);

    /* best fit keeps fragmentation low and is independent of history order */
    for (b = first_block; b != -1; b = blocks[b].next)
    {
        if (blocks[b].tag != 0 || blocks[b].size < size)
            continue;
        if (best == -1 || blocks[b].size < blocks[best].size)
            best = b;
    }
    if (best == -1)
        return NULL;

    rest = blocks[best].size - size;
    if (rest >= ALIGN * 4)
    {
        int nb = new_block_slot();

        if (nb >= 0)
        {
            blocks[nb].offset = blocks[best].offset + size;
            blocks[nb].size = rest;
            blocks[nb].tag = 0;
            blocks[nb].next = blocks[best].next;
            blocks[best].next = nb;
            blocks[best].size = size;
        }
    }
    blocks[best].tag = tag;
    M_Set(arena + blocks[best].offset, 0, blocks[best].size);
    return arena + blocks[best].offset;
}

static int block_of(const void *p)
{
    int b;
    int off = (int)((const byte *)p - arena);

    for (b = first_block; b != -1; b = blocks[b].next)
        if (blocks[b].offset == off && blocks[b].tag != 0)
            return b;
    return -1;
}

void M_Free(void *p)
{
    int b;

    if (p == NULL)
        return;
    b = block_of(p);
    if (b < 0)
        return;
    blocks[b].tag = 0;
    merge_free();
}

void M_FreeTag(int tag)
{
    int b;

    for (b = first_block; b != -1; b = blocks[b].next)
        if (blocks[b].tag == tag)
            blocks[b].tag = 0;
    merge_free();
}

int M_Used(void)
{
    int b, used = 0;

    for (b = first_block; b != -1; b = blocks[b].next)
        if (blocks[b].tag != 0)
            used += blocks[b].size;
    return used;
}

int M_Largest(void)
{
    int b, best = 0;

    for (b = first_block; b != -1; b = blocks[b].next)
        if (blocks[b].tag == 0 && blocks[b].size > best)
            best = blocks[b].size;
    return best;
}

/* returns 0 if the block chain covers the arena exactly once */
int M_CheckHeap(void)
{
    int b, expect = 0, count = 0;

    for (b = first_block; b != -1; b = blocks[b].next)
    {
        if (blocks[b].offset != expect)
            return 1;
        expect += blocks[b].size;
        if (++count > MAX_BLOCKS)
            return 2;
    }
    return expect == ARENA_SIZE ? 0 : 3;
}

void M_Copy(void *dst, const void *src, int n)
{
    byte *d = dst;
    const byte *s = src;

    if (d < s)
    {
        while (n-- > 0)
            *d++ = *s++;
    }
    else
    {
        d += n;
        s += n;
        while (n-- > 0)
            *--d = *--s;
    }
}

void M_Set(void *dst, int v, int n)
{
    byte *d = dst;

    while (n-- > 0)
        *d++ = (byte)v;
}

int M_Compare(const void *a, const void *b, int n)
{
    const byte *x = a, *y = b;

    while (n-- > 0)
    {
        if (*x != *y)
            return *x < *y ? -1 : 1;
        x++;
        y++;
    }
    return 0;
}
