/* Pixel mixing and helpers shared by tile.c and gfx.c.
 * Written for the PlayStation 2 port; it replaces look-up tables (which would push everything else out of the
 * 8 KB data cache) by arithmetic, and works on 8 pixels at a time where it can. */
#ifndef _BLEND_H_
#define _BLEND_H_

#define ALWAYS_INLINE static inline __attribute__((always_inline))

typedef uint64_t __attribute__((may_alias)) Eight; /* 8 depths or 8 tile pixels */
typedef struct { uint64_t v; } __attribute__((packed, may_alias)) LooseEight;

#define EACH8(x)   ((uint64_t) (x) * 0x0101010101010101ull)
#define TOP_BITS   0x8080808080808080ull
/* Is any of the 8 bytes zero? */
#define ANY_ZERO8(x) (((x) - 0x0101010101010101ull) & ~(x) & TOP_BITS)
/* Top bit set in each byte whose depth is below the limit (depths stay below 0x80) */
#define DEPTH_PASSES(depths, limits) (~(((depths) | TOP_BITS) - (limits)) & TOP_BITS)

enum { PLAIN, ADD, ADD_HALF, SUB, SUB_HALF, ADD_FIXED_HALF, SUB_FIXED_HALF };

/* What a pixel of colour c becomes. sub: what the sub-screen has there (0 no mixing, 1 the fixed colour, more: a pixel) */
ALWAYS_INLINE uint32_t Blend(const int mode, uint32_t c, const uint16_t* under, uint32_t sub, uint32_t fixed)
{
   switch (mode)
   {
   case ADD:
      return sub ? COLOR_ADD(c, sub == 1 ? fixed : *under) : c;
   case ADD_HALF:
      return sub ? sub == 1 ? COLOR_ADD(c, fixed) : COLOR_ADD1_2(c, *under) : c;
   case SUB:
      return sub ? COLOR_SUB(c, sub == 1 ? fixed : *under) : c;
   case SUB_HALF:
      return sub ? sub == 1 ? COLOR_SUB(c, fixed) : COLOR_SUB1_2(c, *under) : c;
   case ADD_FIXED_HALF:
      return sub == 1 ? COLOR_ADD1_2(c, fixed) : c;
   case SUB_FIXED_HALF:
      return sub == 1 ? COLOR_SUB1_2(c, fixed) : c;
   default:
      return c;
   }
}

/* 0xff in each byte that has its top bit set in x, 0 in the others */
#define WHOLE_BYTES(x) ((x) - ((x) >> 7) | (x))
/* Top bit set in each byte that is not zero (for bytes of any value) */
#define NONZERO8(x) ((((x) & ~TOP_BITS) + ~TOP_BITS | (x)) & TOP_BITS)

/* 0xff in each byte whose depth is below the limit */
ALWAYS_INLINE uint64_t PassMask(uint64_t depths, uint64_t limits)
{
#ifdef _EE
   uint64_t m;
   __asm__("pcgtb %0, %1, %2" : "=r"(m) : "r"(limits), "r"(depths));
   return m;
#else
   uint64_t m = DEPTH_PASSES(depths, limits);
   return WHOLE_BYTES(m);
#endif
}

/* 0xff in each byte that is not zero */
ALWAYS_INLINE uint64_t NonzeroMask(uint64_t x)
{
#ifdef _EE
   uint64_t m;
   __asm__("pceqb %0, %1, $0\n\tpnor %0, %0, $0" : "=r"(m) : "r"(x));
   return m;
#else
   uint64_t m = NONZERO8(x);
   return WHOLE_BYTES(m);
#endif
}

/* Masks for 8 depths made into masks for 2 x 4 pixels */
ALWAYS_INLINE void Widen(uint64_t m, uint64_t* left, uint64_t* right)
{
#ifdef _EE
   uint64_t l, r;
   __asm__("pextlb %0, %2, %2\n\tpcpyud %1, %0, %0" : "=&r"(l), "=r"(r) : "r"(m));
   *left = l;
   *right = r;
#else
   uint64_t l = m & 0xffffffff, r = m >> 32;
   l = (l | l << 16) & 0x0000ffff0000ffffull;
   r = (r | r << 16) & 0x0000ffff0000ffffull;
   l = (l | l << 8) & 0x00ff00ff00ff00ffull;
   r = (r | r << 8) & 0x00ff00ff00ff00ffull;
   *left = l | l << 8;
   *right = r | r << 8;
#endif
}

#ifdef _EE
/* Stores those of 8 colours (at a multiple of 16) that the mask lets through; s can be at any pixel */
ALWAYS_INLINE void Merge8(uint16_t* s, const uint16_t* colours, uint64_t mask)
{
   uint64_t a, b, t, u;
   __asm__ volatile(
      "lq     %[a], 0(%[c])\n\tpextlb %[u], %[mask], %[mask]\n\t"
      "ldl    %[b], 7(%[s])\n\tldr    %[b], 0(%[s])\n\tldl    %[t], 15(%[s])\n\tldr    %[t], 8(%[s])\n\t"
      "pcpyld %[b], %[t], %[b]\n\tpxor   %[a], %[a], %[b]\n\tpand   %[a], %[a], %[u]\n\tpxor   %[a], %[a], %[b]\n\t"
      "pcpyud %[t], %[a], %[a]\n\t"
      "sdl    %[a], 7(%[s])\n\tsdr    %[a], 0(%[s])\n\tsdl    %[t], 15(%[s])\n\tsdr    %[t], 8(%[s])"
      : [a] "=&r"(a), [b] "=&r"(b), [t] "=&r"(t), [u] "=&r"(u) : [c] "r"(colours), [mask] "r"(mask), [s] "r"(s) : "memory");
}
#endif

/* Fills whole blocks of 64 bytes, from an address that is a multiple of 16 */
ALWAYS_INLINE void Fill64(void* at, uint64_t v, uint32_t bytes)
{
   uint64_t* p = (uint64_t*) at;
   uint64_t* const end = p + bytes / 8;
#ifdef _EE
   __asm__("pcpyld %0, %0, %0" : "+r"(v));
   for (; p != end; p += 8)
      __asm__ volatile("sq %1, 0(%0)\n\tsq %1, 16(%0)\n\tsq %1, 32(%0)\n\tsq %1, 48(%0)" :: "r"(p), "r"(v) : "memory");
#else
   for (; p != end; p += 8)
      p[0] = p[1] = p[2] = p[3] = p[4] = p[5] = p[6] = p[7] = v;
#endif
}

ALWAYS_INLINE uint64_t Reverse8(uint64_t x)
{
#ifdef _EE
   uint64_t a, b;
   __asm__("prevh %0, %2\n\tpsrlh %1, %0, 8\n\tpsllh %0, %0, 8\n\tpor %0, %0, %1" : "=&r"(a), "=&r"(b) : "r"(x));
   return a;
#else
   return __builtin_bswap64(x);
#endif
}

#ifdef _EE
/* Blend for 8 pixels at once, in the 128-bit registers. Constants of 8 equal halfwords, in this order: */
static const uint16_t __attribute__((aligned(16))) Halves[9][8] = {
#define H(x) {x, x, x, x, x, x, x, x}
   H(1), H(0x7C1F), H(0x03E0), H(0x8020), H(0x0400), H(0x7BDE), H(0x0421), H(0x8420), H(0x4210)
#undef H
};

/* a: the colours; b: what the sub-screen has there, or the fixed colour, or 0; r: the result; t, u, v, w: scratch */
#define MMI_ADD_FULL \
   "lq    %[t], 16(%[k])\n lq    %[u], 32(%[k])\n" \
   "pand  %[r], %[a], %[t]\n pand  %[v], %[b], %[t]\n paddh %[r], %[r], %[v]\n" \
   "pand  %[w], %[a], %[u]\n pand  %[v], %[b], %[u]\n paddh %[w], %[w], %[v]\n" \
   "lq    %[v], 48(%[k])\n pand  %[v], %[v], %[r]\n pand  %[r], %[r], %[t]\n" \
   "lq    %[t], 64(%[k])\n pand  %[t], %[t], %[w]\n pand  %[w], %[w], %[u]\n" \
   "por   %[v], %[v], %[t]\n por   %[r], %[r], %[w]\n" \
   "psrlh %[t], %[v], 5\n psubh %[v], %[v], %[t]\n por   %[r], %[r], %[v]\n"
#define MMI_SUB_FULL \
   "lq    %[t], 16(%[k])\n lq    %[u], 48(%[k])\n" \
   "pand  %[r], %[a], %[t]\n pand  %[v], %[b], %[t]\n por   %[r], %[r], %[u]\n psubh %[r], %[r], %[v]\n" \
   "pand  %[u], %[u], %[r]\n pand  %[r], %[r], %[t]\n" \
   "lq    %[t], 32(%[k])\n lq    %[w], 64(%[k])\n" \
   "pand  %[v], %[a], %[t]\n por   %[v], %[v], %[w]\n pand  %[t], %[b], %[t]\n psubh %[v], %[v], %[t]\n" \
   "pand  %[w], %[w], %[v]\n por   %[u], %[u], %[w]\n" \
   "lq    %[t], 32(%[k])\n pand  %[v], %[v], %[t]\n por   %[r], %[r], %[v]\n" \
   "psrlh %[t], %[u], 5\n psubh %[u], %[u], %[t]\n pand  %[r], %[r], %[u]\n"
/* these leave the result in t */
#define MMI_ADD_HALF \
   "lq    %[u], 80(%[k])\n pand  %[t], %[a], %[u]\n pand  %[v], %[b], %[u]\n paddh %[t], %[t], %[v]\n psrlh %[t], %[t], 1\n" \
   "lq    %[u], 96(%[k])\n pand  %[v], %[a], %[b]\n pand  %[v], %[v], %[u]\n paddh %[t], %[t], %[v]\n"
#define MMI_SUB_HALF \
   "lq    %[u], 80(%[k])\n lq    %[v], 112(%[k])\n por   %[t], %[a], %[v]\n pand  %[v], %[b], %[u]\n psubh %[t], %[t], %[v]\n psrlh %[t], %[t], 1\n" \
   "lq    %[u], 128(%[k])\n pand  %[u], %[u], %[t]\n psrlh %[v], %[u], 4\n psubh %[u], %[u], %[v]\n pand  %[t], %[t], %[u]\n"
/* the half result where the mask m is set, the full one elsewhere */
#define MMI_CHOOSE(m) "pxor  %[t], %[t], %[r]\n pand  %[t], %[t], %[" m "]\n pxor  %[r], %[r], %[t]\n"

/* each pixel as sub says */
#define MMI_SORT \
      "pextlb %[u], $0, %[sub]\n lq     %[t], 0(%[k])\n" \
      "pcgth  %[pix], %[u], %[t]\n pceqh  %[fix], %[u], %[t]\n" \
      "pcpyld %[v], %[fixed], %[fixed]\n pand   %[v], %[v], %[fix]\n"
#define MMI_BLEND(BODY) \
   __asm__ volatile( \
      ".set push\n .set noreorder\n" \
      "lq     %[a], 0(%[colours])\n" \
      "ldl    %[b], 7(%[under])\n ldr    %[b], 0(%[under])\n ldl    %[t], 15(%[under])\n ldr    %[t], 8(%[under])\n pcpyld %[b], %[t], %[b]\n" \
      BODY \
      "bne    %[mask], %[ones], 1f\n pcpyud %[t], %[r], %[r]\n" \
      "b      2f\n nop\n" \
      "1:\n" \
      "ldl    %[b], 7(%[s])\n ldr    %[b], 0(%[s])\n ldl    %[t], 15(%[s])\n ldr    %[t], 8(%[s])\n pcpyld %[b], %[t], %[b]\n" \
      "pextlb %[u], %[mask], %[mask]\n pxor   %[r], %[r], %[b]\n pand   %[r], %[r], %[u]\n pxor   %[r], %[r], %[b]\n pcpyud %[t], %[r], %[r]\n" \
      "2:\n" \
      "sdl    %[r], 7(%[s])\n sdr    %[r], 0(%[s])\n sdl    %[t], 15(%[s])\n sdr    %[t], 8(%[s])\n" \
      ".set pop" \
      : [a] "=&r"(a), [b] "=&r"(b), [r] "=&r"(r), [t] "=&r"(x), [u] "=&r"(y), [v] "=&r"(z), [w] "=&r"(w), [pix] "=&r"(pix), [fix] "=&r"(fix) \
      : [colours] "r"(colours), [under] "r"(under), [sub] "r"(sub), [fixed] "r"(fixed), [mask] "r"(mask), [ones] "r"(~0ull), [s] "r"(s), [k] "r"(Halves) \
      : "memory")
#define MMI_EITHER "pand  %[b], %[b], %[pix]\n por   %[b], %[b], %[v]\n" /* sub-screen or fixed colour */
#define MMI_FIXED  "por   %[b], %[v], $0\n"                               /* fixed colour only */
#define MMI_ALL_FIXED "pcpyld %[b], %[fixed], %[fixed]\n"
#define MMI_AS_IS  "por   %[r], %[a], $0\n"
#define MMI_RESULT "por   %[r], %[t], $0\n"

ALWAYS_INLINE void Blend8(const int mode, uint16_t* s, const uint16_t* colours, const uint16_t* under, uint64_t sub, uint64_t fixed, uint64_t mask)
{
   uint64_t a, b, r, x, y, z, w, pix, fix;
   if (mode != ADD_FIXED_HALF && mode != SUB_FIXED_HALF && PassMask(EACH8(1), sub) == ~0ull)
   {
      /* the usual case: the sub-screen has a pixel under all of them */
      switch (mode)
      {
      case ADD:      MMI_BLEND(MMI_ADD_FULL); break;
      case ADD_HALF: MMI_BLEND(MMI_ADD_HALF MMI_RESULT); break;
      case SUB:      MMI_BLEND(MMI_SUB_FULL); break;
      default:       MMI_BLEND(MMI_SUB_HALF MMI_RESULT); break;
      }
      return;
   }
   if (sub == EACH8(1))
   {
      /* also usual: the fixed colour for all of them */
      switch (mode)
      {
      case ADD:
      case ADD_HALF:       MMI_BLEND(MMI_ALL_FIXED MMI_ADD_FULL); break;
      case SUB:
      case SUB_HALF:       MMI_BLEND(MMI_ALL_FIXED MMI_SUB_FULL); break;
      case ADD_FIXED_HALF: MMI_BLEND(MMI_ALL_FIXED MMI_ADD_HALF MMI_RESULT); break;
      default:             MMI_BLEND(MMI_ALL_FIXED MMI_SUB_HALF MMI_RESULT); break;
      }
      return;
   }
   switch (mode)
   {
   case ADD:            MMI_BLEND(MMI_SORT MMI_EITHER MMI_ADD_FULL); break;
   case ADD_HALF:       MMI_BLEND(MMI_SORT MMI_EITHER MMI_ADD_FULL MMI_ADD_HALF MMI_CHOOSE("pix")); break;
   case SUB:            MMI_BLEND(MMI_SORT MMI_EITHER MMI_SUB_FULL); break;
   case SUB_HALF:       MMI_BLEND(MMI_SORT MMI_EITHER MMI_SUB_FULL MMI_SUB_HALF MMI_CHOOSE("pix")); break;
   case ADD_FIXED_HALF: MMI_BLEND(MMI_SORT MMI_FIXED MMI_ADD_HALF MMI_AS_IS MMI_CHOOSE("fix")); break;
   default:             MMI_BLEND(MMI_SORT MMI_FIXED MMI_SUB_HALF MMI_AS_IS MMI_CHOOSE("fix")); break;
   }
}
#endif

/* The same for four pixels in a register, all of them mixed with the sub-screen (or the fixed colour) */
typedef struct { uint64_t v; } __attribute__((packed, may_alias)) LooseFour;
#define FOUR(x) ((uint64_t) (x) * 0x0001000100010001ull)

ALWAYS_INLINE uint64_t Blend4(const int mode, uint64_t a, uint64_t b)
{
   uint64_t rb, g, bits;
   switch (mode)
   {
   case ADD:
      rb   = (a & FOUR(0x7C1F)) + (b & FOUR(0x7C1F));
      g    = (a & FOUR(0x03E0)) + (b & FOUR(0x03E0));
      bits = (rb & FOUR(0x8020)) | (g & FOUR(0x0400));
      return (rb & FOUR(0x7C1F)) | (g & FOUR(0x03E0)) | (bits - (bits >> 5));
   case ADD_HALF:
      return (((a & FOUR(0x7BDE)) + (b & FOUR(0x7BDE))) >> 1) + (a & b & FOUR(0x0421));
   case SUB:
      rb   = ((a & FOUR(0x7C1F)) | FOUR(0x8020)) - (b & FOUR(0x7C1F));
      g    = ((a & FOUR(0x03E0)) | FOUR(0x0400)) - (b & FOUR(0x03E0));
      bits = (rb & FOUR(0x8020)) | (g & FOUR(0x0400));
      return ((rb & FOUR(0x7C1F)) | (g & FOUR(0x03E0))) & (bits - (bits >> 5));
   default:
      a    = ((a | FOUR(0x8420)) - (b & FOUR(0x7BDE))) >> 1;
      bits = a & FOUR(0x4210);
      return a & (bits - (bits >> 4));
   }
}
#endif
