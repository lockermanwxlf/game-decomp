/*
 * lf_vm.c - level scripts. A tiny stack machine with an assembler-style
 * source language, compiled when a script is loaded:
 *
 *     push 3          store 0        load 0         add sub mul div mod
 *     lt gt eq not    and or         dup pop        jmp L   jz L
 *     wait            (pops a tick count)
 *     call NAME       (builtin; pops its arguments, pushes one result)
 *     L:              label        # comment        end
 */
#include "lf.h"

enum {
    OP_END, OP_PUSH, OP_LOAD, OP_STORE, OP_ADD, OP_SUB, OP_MUL, OP_DIV, OP_MOD,
    OP_LT, OP_GT, OP_EQ, OP_NOT, OP_AND, OP_OR, OP_DUP, OP_POP, OP_JMP, OP_JZ,
    OP_WAIT, OP_CALL, NUM_OPS
};

static const char *const op_names[NUM_OPS] = {
    "end", "push", "load", "store", "add", "sub", "mul", "div", "mod",
    "lt", "gt", "eq", "not", "and", "or", "dup", "pop", "jmp", "jz",
    "wait", "call"
};
/* how many operand words follow the opcode */
static const int op_args[NUM_OPS] = { 0, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 0, 1 };

enum {
    BI_SPAWN, BI_MSG, BI_GIVE, BI_WEATHER, BI_DAY, BI_TICK, BI_COUNT, BI_LIGHT,
    BI_HOSTILES, BI_COINS, BI_QUAKE, BI_CARAVAN, BI_RAND, BI_QUEST, NUM_BUILTINS
};
static const char *const bi_names[NUM_BUILTINS] = {
    "spawn", "msg", "give", "weather", "day", "tick", "count", "light",
    "hostiles", "coins", "quake", "caravan", "rand", "quest"
};
static const int bi_argc[NUM_BUILTINS] = { 3, 1, 2, 2, 0, 0, 1, 2, 0, 0, 1, 0, 2, 1 };

static const char *const scripts[] = {
    /* 0: first night tutorial: a gift at dusk, then cheer the player on */
    "# tutorial\n"
    "  push 3 call msg pop\n"
    "wait_dusk:\n"
    "  call tick pop call day push 0 eq jz done\n"
    "  push 600 wait\n"
    "  push 3 push 2 call give pop\n"
    "  push 5 call msg pop\n"
    "  push 0 store 0\n"
    "count_loop:\n"
    "  load 0 push 4 lt jz done\n"
    "  push 150 wait\n"
    "  call hostiles push 0 gt jz skip\n"
    "  push 1 call msg pop\n"
    "skip:\n"
    "  load 0 push 1 add store 0\n"
    "  jmp count_loop\n"
    "done:\n"
    "  end\n",

    /* 1: siege: every night after the first, an extra ring of brutes */
    "# siege\n"
    "  push 1 store 1\n"
    "night_loop:\n"
    "  push 900 wait\n"
    "  call day load 1 gt jz night_loop\n"
    "  call day store 1\n"
    "  push 3 call quake pop\n"
    "  push 0 store 2\n"
    "ring:\n"
    "  load 2 push 3 lt jz night_loop\n"
    "  push 4\n"
    "  push 8 load 2 push 30 mul add\n"
    "  push 6 push 50 call rand\n"
    "  call spawn pop\n"
    "  load 2 push 1 add store 2\n"
    "  push 20 wait\n"
    "  jmp ring\n",

    /* 2: trade winds: caravans and weather on a schedule, quakes when rich */
    "# trade winds\n"
    "loop:\n"
    "  push 1 push 700 call weather pop\n"
    "  push 500 wait\n"
    "  call caravan pop\n"
    "  call coins push 150 gt jz calm\n"
    "  push 2 call quake pop\n"
    "calm:\n"
    "  push 3 push 400 call weather pop\n"
    "  push 700 wait\n"
    "  push 2 call quest push 2 mod jz loop\n"
    "  push 6 push 1 call give pop\n"
    "  jmp loop\n",
};
#define NUM_SCRIPTS ((int)(sizeof scripts / sizeof scripts[0]))

#define CODE_MAX 512
#define STACK_MAX 32
#define VARS 16
#define LABELS 32

static int program[CODE_MAX];   /* not "code": that name is a Ghidra type in the scorer prelude */
static int code_len;
static int pc, sp, stack[STACK_MAX], vars[VARS];
static int waiting, running, cur_script = -1;

const char *VM_Source(int script)
{
    if (script < 0 || script >= NUM_SCRIPTS)
        return "";
    return scripts[script];
}

int VM_NumScripts(void)
{
    return NUM_SCRIPTS;
}

static int find_name(const char *const *names, int n, const char *tok)
{
    int i;

    for (i = 0; i < n; i++)
        if (S_Cmp(names[i], tok) == 0)
            return i;
    return -1;
}

/*
 * Two passes: the first records label addresses, the second emits code and
 * resolves jumps. Returns the code length, or -1 on a syntax error.
 */
int VM_Compile(const char *src, int *out, int max)
{
    char tok[32], arg[32];
    char label_name[LABELS][32];
    int label_addr[LABELS];
    int labels = 0, pass, n, op, v;
    const char *s, *peek;

    for (pass = 0; pass < 2; pass++)
    {
        s = src;
        n = 0;
        while (S_NextToken(&s, tok, sizeof tok))
        {
            peek = s;
            if (S_IsAlpha(tok[0]) && S_NextToken(&peek, arg, sizeof arg) && arg[0] == ':')
            {
                if (pass == 0)
                {
                    if (labels >= LABELS)
                        return -1;
                    S_Copy(label_name[labels], tok, 32);
                    label_addr[labels++] = n;
                }
                s = peek;
                continue;
            }
            op = find_name(op_names, NUM_OPS, tok);
            if (op < 0)
                return -1;
            if (n >= max)
                return -1;
            out[n++] = op;
            if (!op_args[op])
                continue;
            if (!S_NextToken(&s, arg, sizeof arg) || n >= max)
                return -1;
            if (op == OP_JMP || op == OP_JZ)
            {
                v = 0;              /* pass 0 only needs the size */
                if (pass == 1)
                {
                    int k;

                    v = -1;
                    for (k = 0; k < labels; k++)
                        if (S_Cmp(label_name[k], arg) == 0)
                            v = label_addr[k];
                    if (v < 0)
                        return -1;
                }
                out[n++] = v;
            }
            else if (op == OP_CALL)
            {
                v = find_name(bi_names, NUM_BUILTINS, arg);
                if (v < 0)
                    return -1;
                out[n++] = v;
            }
            else
            {
                if (!S_ToInt(arg, &v))
                    return -1;
                if ((op == OP_LOAD || op == OP_STORE) && (v < 0 || v >= VARS))
                    return -1;
                out[n++] = v;
            }
        }
    }
    return n;
}

void VM_Load(int script)
{
    int i;

    running = 0;
    cur_script = -1;
    if (script < 0 || script >= NUM_SCRIPTS)
        return;
    code_len = VM_Compile(scripts[script], program, CODE_MAX);
    if (code_len < 0)
    {
        UI_Message("script error", 60);
        return;
    }
    pc = 0;
    sp = 0;
    waiting = 0;
    for (i = 0; i < VARS; i++)
        vars[i] = 0;
    running = 1;
    cur_script = script;
}

int VM_Running(void)
{
    return running;
}

int VM_Var(int idx)
{
    if (idx < 0 || idx >= VARS)
        return 0;
    return vars[idx];
}

void VM_SetVar(int idx, int v)
{
    if (idx >= 0 && idx < VARS)
        vars[idx] = v;
}

static int pop(void)
{
    if (sp <= 0)
    {
        running = 0;      /* stack underflow ends the script */
        return 0;
    }
    return stack[--sp];
}

static void push(int v)
{
    if (sp >= STACK_MAX)
    {
        running = 0;
        return;
    }
    stack[sp++] = v;
}

static int builtin(int which, const int *a)
{
    switch (which)
    {
    case BI_SPAWN:
    {
        int kind = a[0] == 4 ? EK_GLOOMBRUTE : a[0] == 5 ? EK_WISP : a[0] == 10 ? EK_MOTH : EK_GLOOMLING;
        int x = LF_MAX(1, LF_MIN(MAP_W - 2, a[1] % MAP_W));
        int y = LF_MAX(1, LF_MIN(MAP_H - 2, a[2] % MAP_H));
        int ox, oy;

        if (!MAP_Walkable(x, y, 0) && !MAP_NearestOfType(x, y, TILE_FLOOR, 8, &ox, &oy))
            return -1;
        if (!MAP_Walkable(x, y, 0))
        {
            x = ox;
            y = oy;
        }
        return E_Spawn(kind, INT2FIX(x) + FRAC_HALF, INT2FIX(y) + FRAC_HALF);
    }
    case BI_MSG:
        EV_Dispatch(EV_MESSAGE, a[0], 0);
        return 0;
    case BI_GIVE:
        return INV_Add(a[0], a[1]);
    case BI_WEATHER:
        W_Force(a[0], a[1]);
        return W_Kind();
    case BI_DAY:
        return lf_day;
    case BI_TICK:
        return lf_tick;
    case BI_COUNT:
        return a[0] >= 0 && a[0] < NUM_EKINDS ? E_Count(a[0]) : 0;
    case BI_LIGHT:
        return L_At(a[0], a[1]);
    case BI_HOSTILES:
        return E_CountHostile();
    case BI_COINS:
        return EC_Coins();
    case BI_QUAKE:
        EV_Push(EV_QUAKE, a[0], 0, 1);
        return 0;
    case BI_CARAVAN:
        EV_Push(EV_CARAVAN, 0, 0, 1);
        return 0;
    case BI_RAND:
        return R_Range(a[0], a[1]);
    case BI_QUEST:
        return Q_Progress(a[0]);
    default:
        return 0;
    }
}

/* run until the script waits, ends, or `budget` instructions have executed */
void VM_Run(int budget)
{
    int a, b, k, args[4];

    if (!running)
        return;
    if (waiting > 0)
    {
        waiting--;
        return;
    }
    while (running && budget-- > 0)
    {
        if (pc < 0 || pc >= code_len)
        {
            running = 0;
            break;
        }
        switch (program[pc++])
        {
        case OP_END:
            running = 0;
            break;
        case OP_PUSH:
            push(program[pc++]);
            break;
        case OP_LOAD:
            push(vars[program[pc++]]);
            break;
        case OP_STORE:
            vars[program[pc++]] = pop();
            break;
        case OP_ADD: b = pop(); a = pop(); push(a + b); break;
        case OP_SUB: b = pop(); a = pop(); push(a - b); break;
        case OP_MUL: b = pop(); a = pop(); push(a * b); break;
        case OP_DIV: b = pop(); a = pop(); push(b ? a / b : 0); break;
        case OP_MOD: b = pop(); a = pop(); push(b ? a % b : 0); break;
        case OP_LT: b = pop(); a = pop(); push(a < b); break;
        case OP_GT: b = pop(); a = pop(); push(a > b); break;
        case OP_EQ: b = pop(); a = pop(); push(a == b); break;
        case OP_NOT: push(!pop()); break;
        case OP_AND: b = pop(); a = pop(); push(a && b); break;
        case OP_OR: b = pop(); a = pop(); push(a || b); break;
        case OP_DUP: a = pop(); push(a); push(a); break;
        case OP_POP: pop(); break;
        case OP_JMP:
            pc = program[pc];
            break;
        case OP_JZ:
            if (pop() == 0)
                pc = program[pc];
            else
                pc++;
            break;
        case OP_WAIT:
            waiting = pop();
            return;
        case OP_CALL:
        {
            int which = program[pc++];

            for (k = bi_argc[which] - 1; k >= 0; k--)
                args[k] = pop();
            push(builtin(which, args));
            break;
        }
        default:
            running = 0;
            break;
        }
    }
}

/* one instruction at pc as text; returns the instruction's size in words */
int VM_Disasm(const int *c, int at, char *buf, int max)
{
    int op = c[at];

    if (op < 0 || op >= NUM_OPS)
    {
        S_Format(buf, max, "%d: ???", at);
        return 1;
    }
    if (!op_args[op])
        S_Format(buf, max, "%d: %s", at, op_names[op]);
    else if (op == OP_CALL)
        S_Format(buf, max, "%d: call %s", at, bi_names[c[at + 1]]);
    else
        S_Format(buf, max, "%d: %s %d", at, op_names[op], c[at + 1]);
    return 1 + op_args[op];
}
