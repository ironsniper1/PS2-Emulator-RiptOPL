#include "../copyright"

#ifndef _GFX_H_
#define _GFX_H_

#include "hot.h"
#include "port.h"
#include "ppu.h"
#include "snes9x.h"

#include <retro_inline.h>

void S9xStartScreenRefresh(void);
void S9xDrawScanLine(uint8_t Line);
void S9xEndScreenRefresh(void);
void S9xSetupOBJ(void);
void S9xUpdateScreen(void);
void RenderLine(uint8_t line);
void S9xBuildDirectColourMaps(void);

bool S9xInitGFX(void);
void S9xDeinitGFX(void);

typedef struct
{
   uint8_t*    Screen_buffer;
   uint8_t*    SubScreen_buffer;
   uint8_t*    ZBuffer_buffer;
   uint8_t*    SubZBuffer_buffer;
   uint8_t*    Screen;
   uint8_t*    SubScreen;
   uint8_t*    ZBuffer;
   uint8_t*    SubZBuffer;
   uint32_t    Pitch;

   int32_t     Delta;
   uint32_t    RealPitch;  /* True pitch of Screen buffer. */
   uint32_t    Pitch2;     /* Same as RealPitch except while using speed up hack for Glide. */
   uint32_t    ZPitch;     /* Pitch of ZBuffer */
   uint32_t    PPL;        /* Number of pixels on each of Screen buffer */
   uint32_t    PPLx2;
   uint32_t    PixSize;
   uint8_t*    S;
   uint8_t*    DB;
   ptrdiff_t   DepthDelta;
   uint8_t     Z1;         /* Depth for comparison */
   uint8_t     Z2;         /* Depth to save */
   uint32_t    FixedColour;
   uint32_t    StartY;
   uint32_t    EndY;
   ClipData*   pCurrentClip;
   uint32_t    Mode7Mask;
   uint32_t    Mode7PriorityMask;
   uint8_t     OBJWidths[128];
   uint8_t     OBJVisibleTiles[128];

   struct
   {
      uint8_t RTOFlags;
      int16_t Tiles;

      struct
      {
         int8_t  Sprite;
         uint8_t Line;
      } OBJ[32];
   } OBJLines [SNES_HEIGHT_EXTENDED];

   uint8_t     r212c;
   uint8_t     r212d;
   uint8_t     r2130;
   uint8_t     r2131;
   bool        Pseudo;
} SGFX;

/* External port interface which must be implemented or initialised for each port. */
extern HOT SGFX GFX;

typedef struct
{
   struct
   {
      uint16_t VOffset;
      uint16_t HOffset;
   } BG [4];
} SLineData;
#ifdef _EE
#define LineData ((SLineData*) FastTables.Lines)
#else
extern SLineData LineData [240];
#endif

#define H_FLIP 0x4000
#define V_FLIP 0x8000
#define BLANK_TILE 2

typedef struct
{
   uint32_t TileSize;
   uint32_t BitShift;
   uint32_t TileShift;
   uint32_t TileAddress;
   uint32_t NameSelect;
   uint32_t SCBase;
   uint32_t StartPalette;
   uint32_t PaletteShift;
   uint32_t PaletteMask;
   uint8_t* Buffer;
   uint8_t* Buffered;
   bool     DirectColourMode;
} SBG;

typedef struct
{
   int16_t MatrixA;
   int16_t MatrixB;
   int16_t MatrixC;
   int16_t MatrixD;
   int16_t CentreX;
   int16_t CentreY;
} SLineMatrixData;

void S9xInitTiles(void);
extern HOT SBG BG;
extern uint16_t DirectColourMaps [8][256];

extern uint8_t mul_brightness [16][32];

/* Could use BSWAP instruction on Intel port... */
#define SWAP_DWORD(dword) dword = ((((dword) & 0x000000ff) << 24) \
                                |  (((dword) & 0x0000ff00) <<  8) \
                                |  (((dword) & 0x00ff0000) >>  8) \
                                |  (((dword) & 0xff000000) >> 24))

#ifdef FAST_LSB_WORD_ACCESS
#define READ_2BYTES(s)     (*(uint16_t *) (s))
#define WRITE_2BYTES(s, d)  *(uint16_t *) (s) = (d)
#elif defined(MSB_FIRST)
#define READ_2BYTES(s)     (*(uint8_t *) (s) | (*((uint8_t *) (s) + 1) << 8))
#define WRITE_2BYTES(s, d)  *(uint8_t *) (s) = (d), *((uint8_t *) (s) + 1) = (d) >> 8
#else
#define READ_2BYTES(s)     (*(uint16_t *) (s))
#define WRITE_2BYTES(s, d)  *(uint16_t *) (s) = (d)
#endif

#define SUB_SCREEN_DEPTH 0
#define MAIN_SCREEN_DEPTH 32

/* Colour sums on three 5-bit fields at once: Snes9x's results, without its look-up table for the last one. */
static INLINE uint16_t COLOR_ADD(uint32_t C1, uint32_t C2)
{
   uint32_t rb    = (C1 & 0x7C1F) + (C2 & 0x7C1F);
   uint32_t g     = (C1 & 0x03E0) + (C2 & 0x03E0);
   uint32_t carry = (rb & 0x8020) | (g & 0x0400);
   return (rb & 0x7C1F) | (g & 0x03E0) | (carry - (carry >> 5));
}

static INLINE uint16_t COLOR_ADD1_2(uint32_t C1, uint32_t C2)
{
   return (((C1 & 0x7BDE) + (C2 & 0x7BDE)) >> 1) + (C1 & C2 & 0x0421);
}

static INLINE uint16_t COLOR_SUB(uint32_t C1, uint32_t C2)
{
   uint32_t rb   = ((C1 & 0x7C1F) | 0x8020) - (C2 & 0x7C1F);
   uint32_t g    = ((C1 & 0x03E0) | 0x0400) - (C2 & 0x03E0);
   uint32_t keep = (rb & 0x8020) | (g & 0x0400);
   return ((rb & 0x7C1F) | (g & 0x03E0)) & (keep - (keep >> 5));
}

static INLINE uint16_t COLOR_SUB1_2(uint32_t C1, uint32_t C2)
{
   uint32_t v    = ((C1 | 0x8420) - (C2 & 0x7BDE)) >> 1;
   uint32_t keep = v & 0x4210;
   return v & (keep - (keep >> 4));
}

typedef void (*NormalTileRenderer)(uint32_t Tile, int32_t Offset, uint32_t StartLine, uint32_t LineCount);
typedef void (*ClippedTileRenderer)(uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Width, uint32_t StartLine, uint32_t LineCount);
typedef void (*LargePixelRenderer)(uint32_t Tile, int32_t Offset, uint32_t StartPixel, uint32_t Pixels, uint32_t StartLine, uint32_t LineCount);
#endif
