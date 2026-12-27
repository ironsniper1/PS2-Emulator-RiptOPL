#ifndef _HOT_H_
#define _HOT_H_
/* The most used variables go in the small-data section, where the PS2 reaches them in one instruction. */
#ifdef _EE
#define HOT __attribute__((section(".sdata")))
#else
#define HOT
#endif

/* The tables that every instruction goes through are copied to the PS2's scratchpad: 16 KB as fast as the data cache,
 * that nothing else can push out. */
#ifdef _EE
typedef struct
{
   void (*Main [5][256])(void);
   void (*Apu [256])(void);
   unsigned char ApuCycles [256];
   unsigned short Row [8];         /* a tile's pixels on their way to the screen */
   unsigned short Colors [256];    /* the palette, ready for the screen */
   unsigned short Lines [240][8];  /* where the backgrounds are, for each line */
} SFastTables;
#define FastTables (*(SFastTables*) 0x70000000)
#endif
#endif
