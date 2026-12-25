#ifndef _HOT_H_
#define _HOT_H_
/* The most used variables go in the small-data section, where the PS2 reaches them in one instruction. */
#ifdef _EE
#define HOT __attribute__((section(".sdata")))
#else
#define HOT
#endif
#endif
