#include "../copyright"

/* Tile drawing. Rewritten for the PlayStation 2 port: the same results as Snes9x 2005's tile.c and tile.h, but one
 * template for all kinds of tile, with everything that stays the same during a tile kept in registers. */

#include "snes9x.h"

#include "memmap.h"
#include "ppu.h"
#include "display.h"
#include "gfx.h"
#include "blend.h"

#define SOLID_TILE 3 /* like BLANK_TILE, for a tile with no see-through pixel */

static uint64_t Spread[256]; /* bit 7 to bit 0 of a byte, as the lowest bits of 8 bytes in memory order */

void S9xInitTiles(void)
{
   int i, x;
   for (i = 0; i < 256; i++)
   {
      uint8_t* v = (uint8_t*) &Spread[i];
      for (x = 0; x < 8; x++)
         v[x] = i >> (7 - x) & 1;
   }
}

static uint8_t ConvertTile(uint8_t* pCache, uint32_t TileAddr)
{
   const uint8_t* tp = &Memory.VRAM[TileAddr];
   Eight* p = (Eight*) pCache;
   uint64_t any = 0, holes = 0;
   const uint32_t depth = BG.BitShift;
   int line;

   for (line = 0; line < 8; line++, tp += 2)
   {
      uint64_t v = Spread[tp[0]] | Spread[tp[1]] << 1;
      if (depth >= 4)
         v |= Spread[tp[16]] << 2 | Spread[tp[17]] << 3;
      if (depth == 8)
         v |= Spread[tp[32]] << 4 | Spread[tp[33]] << 5 | Spread[tp[48]] << 6 | Spread[tp[49]] << 7;
      *p++ = v;
      any |= v;
      holes |= ANY_ZERO8(v);
   }
   return !any ? BLANK_TILE : holes ? 1 : SOLID_TILE;
}

/* The cached pixels of a tile and its colours; returns BLANK_TILE if there is nothing to draw */
ALWAYS_INLINE uint32_t FindTile(uint32_t Tile, uint8_t** pixels, const uint16_t** colours)
{
   uint32_t state, number;
   uint32_t addr = BG.TileAddress + ((Tile & 0x3ff) << BG.TileShift);

   if (Tile & 0x100)
      addr += BG.NameSelect;
   addr &= 0xffff;
   number = addr >> BG.TileShift;
   *pixels = &BG.Buffer[number << 6];
   state = BG.Buffered[number];
   if (!state)
      BG.Buffered[number] = state = ConvertTile(*pixels, addr);
   if (state == BLANK_TILE)
      return state;
   if (BG.DirectColourMode)
   {
      if (IPPU.DirectColourMapsNeedRebuild)
         S9xBuildDirectColourMaps();
      *colours = DirectColourMaps[(Tile >> 10) & BG.PaletteMask];
   }
   else
      *colours = &ScreenColors[(((Tile >> 10) & BG.PaletteMask) << BG.PaletteShift) + BG.StartPalette];
   return state;
}

/* Pixel n from the left; bp points at the row, 8 bytes */
#define PIXEL(n) bp[flip ? 7 - (n) : (n)]
#define EIGHT(DO) DO(0) DO(1) DO(2) DO(3) DO(4) DO(5) DO(6) DO(7)

#ifdef MSB_FIRST
#define PLACE(n) (48 - 16 * (n))
#else
#define PLACE(n) (16 * (n))
#endif
#define GATHER4(at) \
   ((uint64_t) colours[PIXEL((at) + 0)] << PLACE(0) | (uint64_t) colours[PIXEL((at) + 1)] << PLACE(1) | \
    (uint64_t) colours[PIXEL((at) + 2)] << PLACE(2) | (uint64_t) colours[PIXEL((at) + 3)] << PLACE(3))
#define COPY(n) \
   s[n] = colours[PIXEL(n)];
#define PLOT(n) \
   if ((p = PIXEL(n))) \
   { \
      s[n] = Blend(mode, colours[p], &s[delta + (n)], mode == PLAIN ? 0 : sub[n], fixed); \
      d[n] = z2; \
   }
#define TEST_AND_PLOT(n) \
   if ((p = PIXEL(n)) && d[n] < z1) \
   { \
      s[n] = Blend(mode, colours[p], &s[delta + (n)], mode == PLAIN ? 0 : sub[n], fixed); \
      d[n] = z2; \
   }

#ifndef _EE
/* Mixes 8 pixels with the sub-screen and stores those that mask lets through (the PS2 uses Blend8) */
ALWAYS_INLINE void BlendRow(const int mode, uint16_t* s, const uint8_t* sub, int32_t delta, uint64_t left, uint64_t right, uint64_t mask, uint32_t fixed)
{
   const int with_fixed_only = mode == ADD_FIXED_HALF || mode == SUB_FIXED_HALF;
   const int full = mode == ADD || mode == ADD_HALF ? ADD : SUB;
   const int half = mode == ADD_FIXED_HALF ? ADD_HALF : mode == SUB_FIXED_HALF ? SUB_HALF : mode;
   uint64_t under = ((const LooseEight*) sub)->v, l, r;

   if (under == EACH8(1)) /* all of them with the fixed colour */
   {
      left = Blend4(with_fixed_only ? half : full, left, FOUR(fixed));
      right = Blend4(with_fixed_only ? half : full, right, FOUR(fixed));
   }
   else
   {
      uint64_t pixel = ~DEPTH_PASSES(under, EACH8(2)) & TOP_BITS; /* where the sub-screen has a pixel */
      if (!with_fixed_only && pixel == TOP_BITS)
      {
         left = Blend4(mode, left, ((const LooseFour*) &s[delta])->v);
         right = Blend4(mode, right, ((const LooseFour*) &s[delta + 4])->v);
      }
      else
      {
         uint64_t colour = NONZERO8(under) & ~pixel; /* where it has the fixed colour */
         if (colour)
         {
            Widen(WHOLE_BYTES(colour), &l, &r);
            left ^= (left ^ Blend4(with_fixed_only ? half : full, left, FOUR(fixed))) & l;
            right ^= (right ^ Blend4(with_fixed_only ? half : full, right, FOUR(fixed))) & r;
         }
         if (!with_fixed_only && pixel)
         {
            Widen(WHOLE_BYTES(pixel), &l, &r);
            left ^= (left ^ Blend4(mode, left, ((const LooseFour*) &s[delta])->v)) & l;
            right ^= (right ^ Blend4(mode, right, ((const LooseFour*) &s[delta + 4])->v)) & r;
         }
      }
   }
   if (mask != ~0ull)
   {
      uint64_t was_left = ((const LooseFour*) s)->v, was_right = ((const LooseFour*) &s[4])->v;
      Widen(mask, &l, &r);
      left = was_left ^ ((was_left ^ left) & l);
      right = was_right ^ ((was_right ^ right) & r);
   }
   ((LooseFour*) s)->v = left;
   ((LooseFour*) &s[4])->v = right;
}
#endif

/* wide: 1 draws pixels 2 wide, 2 draws them 2 wide and 2 high */
ALWAYS_INLINE void DrawRows(const int mode, const int wide, const int flip, const int clipped, const uint8_t* bp, int step, int32_t Offset,
                            uint32_t StartPixel, uint32_t EndPixel, uint32_t LineCount, const uint16_t* colours, uint32_t state)
{
   const uint32_t z1 = GFX.Z1, z2 = GFX.Z2, ppl = GFX.PPL;
   const uint64_t limits = EACH8(z1), fresh = EACH8(z2);
   uint16_t* s = (uint16_t*) GFX.S + Offset;
   uint8_t* d = (mode == PLAIN ? GFX.DB : GFX.ZBuffer) + Offset;
   const uint8_t* sub = GFX.SubZBuffer + Offset;
   const int32_t delta = GFX.Delta;
   const uint32_t fixed = GFX.FixedColour;
#ifdef _EE
   const uint64_t fixed4 = mode == PLAIN ? 0 : FOUR(fixed);
#endif
   uint32_t p;
   int32_t n;

   do
   {
      if (!*(const Eight*) bp)
         ;
      else if (wide)
      {
         for (n = StartPixel; n < (int32_t) EndPixel; n++)
            if ((p = PIXEL(n)) && d[n * 2] < z1)
            {
               s[n * 2] = s[n * 2 + 1] = colours[p];
               d[n * 2] = d[n * 2 + 1] = z2;
               if (wide == 2)
               {
                  int32_t below = (GFX.RealPitch >> 1) + n * 2;
                  s[below] = s[below + 1] = colours[p];
                  d[below] = d[below + 1] = z2;
               }
            }
      }
      else if (clipped)
      {
         for (n = StartPixel; n < (int32_t) EndPixel; n++)
            TEST_AND_PLOT(n)
      }
      else
      {
         uint64_t depths = ((const LooseEight*) d)->v;
         uint64_t passes = PassMask(depths, limits);
#ifdef _EE
         if (mode == PLAIN)
         {
            if (state != SOLID_TILE)
            {
               uint64_t row = NonzeroMask(*(const Eight*) bp);
               passes &= flip ? Reverse8(row) : row;
            }
            if (passes == ~0ull)
            {
               EIGHT(COPY)
               ((LooseEight*) d)->v = fresh;
            }
            else if (passes)
            {
               uint16_t* const c = FastTables.Row;
#define COLLECT(n) c[n] = colours[PIXEL(n)];
               EIGHT(COLLECT)
               Merge8(s, c, passes);
               ((LooseEight*) d)->v = depths ^ ((depths ^ fresh) & passes);
            }
         }
#else
         if (mode == PLAIN)
         {
            if (passes == ~0ull)
            {
               if (state == SOLID_TILE)
               {
                  EIGHT(COPY)
                  ((LooseEight*) d)->v = fresh;
               }
               else
               {
                  EIGHT(PLOT)
               }
            }
            else if (passes)
            {
               EIGHT(TEST_AND_PLOT)
            }
         }
#endif
         else
         {
            if (state != SOLID_TILE)
            {
               uint64_t row = NonzeroMask(*(const Eight*) bp);
               passes &= flip ? Reverse8(row) : row;
            }
            if (passes)
            {
#ifdef _EE
               uint16_t* const c = FastTables.Row;
               EIGHT(COLLECT)
               Blend8(mode, s, c, &s[delta], ((const LooseEight*) sub)->v, fixed4, passes);
#else
               BlendRow(mode, s, sub, delta, GATHER4(0), GATHER4(4), passes, fixed);
#endif
               ((LooseEight*) d)->v = depths ^ ((depths ^ fresh) & passes);
            }
         }
      }
      bp += step;
      s += ppl;
      d += ppl;
      sub += ppl;
   } while (--LineCount);
}

ALWAYS_INLINE void DrawTileAs(const int mode, const int wide, const int clipped, uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Width,
                              uint32_t StartLine, uint32_t LineCount)
{
   uint8_t* bp;
   const uint16_t* colours;
   int step = 8;
   uint32_t state = FindTile(Tile, &bp, &colours);

   if (state == BLANK_TILE || !LineCount)
      return;
   if (Tile & V_FLIP)
   {
      bp += 56 - StartLine;
      step = -8;
   }
   else
      bp += StartLine;
   if (Tile & H_FLIP)
      DrawRows(mode, wide, 1, clipped, bp, step, Offset, StartPixel, StartPixel + Width, LineCount, colours, state);
   else
      DrawRows(mode, wide, 0, clipped, bp, step, Offset, StartPixel, StartPixel + Width, LineCount, colours, state);
}

#define RENDERER(NAME, MODE, WIDE) \
void DrawTile16##NAME(uint32_t Tile, int32_t Offset, uint32_t StartLine, uint32_t LineCount) \
{ \
   DrawTileAs(MODE, WIDE, 0, Tile, Offset, 0, 8, StartLine, LineCount); \
} \
void DrawClippedTile16##NAME(uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Width, uint32_t StartLine, uint32_t LineCount) \
{ \
   DrawTileAs(MODE, WIDE, 1, Tile, Offset, StartPixel, Width, StartLine, LineCount); \
}

RENDERER(, PLAIN, 0)
RENDERER(x2, PLAIN, 1)
RENDERER(x2x2, PLAIN, 2)
RENDERER(Add, ADD, 0)
RENDERER(Add1_2, ADD_HALF, 0)
RENDERER(Sub, SUB, 0)
RENDERER(Sub1_2, SUB_HALF, 0)
RENDERER(FixedAdd1_2, ADD_FIXED_HALF, 0)
RENDERER(FixedSub1_2, SUB_FIXED_HALF, 0)

/* Mosaic: one pixel of a tile, blown up */
ALWAYS_INLINE void DrawLargeAs(const int mode, uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Pixels, uint32_t StartLine, uint32_t LineCount)
{
   const uint32_t z1 = GFX.Z1, z2 = GFX.Z2, ppl = GFX.PPL, fixed = GFX.FixedColour;
   const int32_t delta = GFX.Delta;
   uint8_t* bp;
   const uint16_t* colours;
   uint16_t* s = (uint16_t*) GFX.S + Offset;
   uint8_t* d = (mode == PLAIN ? GFX.DB : GFX.ZBuffer) + Offset;
   const uint8_t* sub = GFX.SubZBuffer + Offset;
   uint32_t c;
   int32_t z;

   if (FindTile(Tile, &bp, &colours) == BLANK_TILE)
      return;
   if (Tile & H_FLIP)
      StartPixel = 7 - StartPixel;
   if (!(c = bp[(Tile & V_FLIP ? 56 - StartLine : StartLine) + StartPixel]))
      return;
   c = colours[c];
   for (; LineCount; LineCount--, s += ppl, d += ppl, sub += ppl)
      for (z = 0; z < (int32_t) Pixels; z++)
         if (d[z] < z1)
         {
            s[z] = Blend(mode, c, &s[delta + z], mode == PLAIN ? 0 : sub[z], fixed);
            d[z] = z2;
         }
}

#define LARGE_RENDERER(NAME, MODE) \
void DrawLargePixel16##NAME(uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Pixels, uint32_t StartLine, uint32_t LineCount) \
{ \
   DrawLargeAs(MODE, Tile, Offset, StartPixel, Pixels, StartLine, LineCount); \
}

LARGE_RENDERER(, PLAIN)
LARGE_RENDERER(Add, ADD)
LARGE_RENDERER(Add1_2, ADD_HALF)
LARGE_RENDERER(Sub, SUB)
LARGE_RENDERER(Sub1_2, SUB_HALF)
