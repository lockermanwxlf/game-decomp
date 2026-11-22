/* Prepended to EVERY spliced candidate (Ghidra baseline and all models alike), so
 * Ghidra's built-in types and helper macros compile. It only adds names; it never
 * changes the meaning of code that doesn't use them. Guarded so a file with several
 * spliced functions gets it once.
 * Assumes x86-64 LP64 and the game's -std=gnu99 build. */
#ifndef GAMEDECOMP_GHIDRA_PRELUDE
#define GAMEDECOMP_GHIDRA_PRELUDE

typedef unsigned char       undefined;
typedef unsigned char       undefined1;
typedef unsigned short      undefined2;
typedef unsigned int        undefined3;    /* no 3-byte type; Ghidra rarely emits it */
typedef unsigned int        undefined4;
typedef unsigned long       undefined5;
typedef unsigned long       undefined6;
typedef unsigned long       undefined7;
typedef unsigned long       undefined8;
typedef unsigned __int128   undefined16;
typedef unsigned char       uchar;
typedef unsigned short      ushort;
typedef unsigned int        uint;
typedef unsigned long       ulong;
typedef long long           longlong;
typedef unsigned long long  ulonglong;
typedef unsigned char       byte;          /* same type as doomtype.h's uint8_t byte */
typedef unsigned short      word;
typedef unsigned int        dword;
typedef unsigned long       qword;
typedef long double         float10;
typedef long                code();        /* unprototyped: (*(code *)p)(args...) is valid in gnu99 */

/* Stack-protector reads: Ghidra prints fs:0x28 as *(long *)(in_FS_OFFSET + 0x28).
 * On x86-64 Linux the fs base is the thread pointer, so this is exact. */
#define in_FS_OFFSET ((long)__builtin_thread_pointer())
void __stack_chk_fail(void);

/* CONCATxy(a, b): a (x bytes) as the high part, b (y bytes) as the low part. */
#define GD_MASK(n) ((n) >= 8 ? ~(unsigned __int128)0 >> (128 - 8 * (n)) : (((unsigned __int128)1 << (8 * (n))) - 1))
#define GD_CONCAT(x, y, a, b) \
    (((((unsigned __int128)(a)) & GD_MASK(x)) << (8 * (y))) | (((unsigned __int128)(b)) & GD_MASK(y)))
#define CONCAT11(a, b) ((ushort)GD_CONCAT(1, 1, a, b))
#define CONCAT12(a, b) ((uint)GD_CONCAT(1, 2, a, b))
#define CONCAT13(a, b) ((uint)GD_CONCAT(1, 3, a, b))
#define CONCAT14(a, b) ((ulong)GD_CONCAT(1, 4, a, b))
#define CONCAT22(a, b) ((uint)GD_CONCAT(2, 2, a, b))
#define CONCAT24(a, b) ((ulong)GD_CONCAT(2, 4, a, b))
#define CONCAT26(a, b) ((ulong)GD_CONCAT(2, 6, a, b))
#define CONCAT28(a, b) ((unsigned __int128)GD_CONCAT(2, 8, a, b))
#define CONCAT31(a, b) ((uint)GD_CONCAT(3, 1, a, b))
#define CONCAT44(a, b) ((ulong)GD_CONCAT(4, 4, a, b))
#define CONCAT48(a, b) ((unsigned __int128)GD_CONCAT(4, 8, a, b))
#define CONCAT71(a, b) ((ulong)GD_CONCAT(7, 1, a, b))
#define CONCAT88(a, b) ((unsigned __int128)GD_CONCAT(8, 8, a, b))

/* SUBxy(v, c): y bytes of the x-byte value v, starting at byte c. */
#define GD_SUB(y, v, c) ((((unsigned __int128)(v)) >> (8 * (c))) & GD_MASK(y))
#define SUB21(v, c) ((uchar)GD_SUB(1, v, c))
#define SUB41(v, c) ((uchar)GD_SUB(1, v, c))
#define SUB42(v, c) ((ushort)GD_SUB(2, v, c))
#define SUB81(v, c) ((uchar)GD_SUB(1, v, c))
#define SUB82(v, c) ((ushort)GD_SUB(2, v, c))
#define SUB84(v, c) ((uint)GD_SUB(4, v, c))
#define SUB161(v, c) ((uchar)GD_SUB(1, v, c))
#define SUB164(v, c) ((uint)GD_SUB(4, v, c))
#define SUB168(v, c) ((ulong)GD_SUB(8, v, c))

/* Zero/sign extension: ZEXTxy(v) widens an x-byte value to y bytes. */
#define ZEXT14(v) ((uint)(uchar)(v))
#define ZEXT24(v) ((uint)(ushort)(v))
#define ZEXT48(v) ((ulong)(uint)(v))
#define ZEXT416(v) ((unsigned __int128)(uint)(v))
#define ZEXT816(v) ((unsigned __int128)(ulong)(v))
#define SEXT14(v) ((int)(signed char)(v))
#define SEXT24(v) ((int)(short)(v))
#define SEXT48(v) ((long)(int)(v))
#define SEXT816(v) ((__int128)(long)(v))

/* Flag helpers. */
#define CARRY1(a, b) ((uchar)((uchar)(a) + (uchar)(b)) < (uchar)(a))
#define CARRY2(a, b) ((ushort)((ushort)(a) + (ushort)(b)) < (ushort)(a))
#define CARRY4(a, b) ((uint)((uint)(a) + (uint)(b)) < (uint)(a))
#define CARRY8(a, b) ((ulong)((ulong)(a) + (ulong)(b)) < (ulong)(a))
#define SCARRY4(a, b) ({ int gd_r; __builtin_add_overflow((int)(a), (int)(b), &gd_r); })
#define SCARRY8(a, b) ({ long gd_r; __builtin_add_overflow((long)(a), (long)(b), &gd_r); })
#define SBORROW4(a, b) ({ int gd_r; __builtin_sub_overflow((int)(a), (int)(b), &gd_r); })
#define SBORROW8(a, b) ({ long gd_r; __builtin_sub_overflow((long)(a), (long)(b), &gd_r); })
#define POPCOUNT(v) __builtin_popcountll((ulonglong)(v))

#endif
