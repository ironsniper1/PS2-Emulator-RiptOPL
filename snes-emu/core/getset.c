#include "../copyright"

#include "ppu.h"
#include "dsp1.h"
#include "cpuexec.h"
#include "sa1.h"
#include "spc7110.h"
#include "obc1.h"
#include "seta.h"


uintptr_t S9xReadMap  [MEMMAP_NUM_BLOCKS] __attribute__((aligned(64)));
uintptr_t S9xWriteMap [MEMMAP_NUM_BLOCKS] __attribute__((aligned(64)));

static uintptr_t Pack(const uint8_t* base, uint32_t block)
{
   uintptr_t p = (uintptr_t) base;
   if (p < MAP_LAST || p >> PACKED_SPEED)
      return 0;
   return p | (uintptr_t) (Memory.MemorySpeed [block] & 31) << PACKED_SPEED | (uintptr_t) (Memory.BlockIsRAM [block] != 0) << PACKED_RAM;
}

void S9xPackMaps(uint32_t block, uint32_t count)
{
   for (; count; count--, block++)
   {
      S9xReadMap [block] = Pack(Memory.Map [block], block);
      S9xWriteMap [block] = Pack(Memory.WriteMap [block], block);
   }
}

/* The second CPU of the SA-1 chip may be waiting for this byte to change */
static void __attribute__((noinline)) SA1Written(const uint8_t* SetAddress)
{
   if (SetAddress == SA1.WaitByteAddress1 || SetAddress == SA1.WaitByteAddress2)
   {
      SA1.Executing = SA1.S9xOpcodes != NULL;
      SA1.WaitCounter = 0;
   }
}

/* Hardware and save memory have a small number in the map instead of an address; the ...Slow functions deal with them. */
static uint8_t __attribute__((noinline)) S9xGetByteSlow(uint32_t Address, uint8_t* GetAddress, int32_t block)
{
   if ((intptr_t) GetAddress != MAP_CPU || !CPU.InDMA)
      CPU.Cycles += Memory.MemorySpeed [block];
   if (GetAddress >= (uint8_t*) MAP_LAST) /* its address did not fit in S9xReadMap */
      return GetAddress [Address & 0xffff];

   switch ((intptr_t) GetAddress)
   {
   case MAP_PPU:
      return S9xGetPPU(Address & 0xffff);
   case MAP_CPU:
      return S9xGetCPU(Address & 0xffff);
   case MAP_DSP:
      return S9xGetDSP(Address & 0xffff);
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
      /*Address & 0x7FFF - offset into bank
       *Address & 0xFF0000 - bank
       *bank >> 1 | offset = s-ram address, unbound
       *unbound & SRAMMask = Sram offset */
      return Memory.SRAM[(((Address & 0xFF0000) >> 1) | (Address & 0x7FFF)) &Memory.SRAMMask];
   case MAP_RONLY_SRAM:
   case MAP_HIROM_SRAM:
      return Memory.SRAM[((Address & 0x7fff) - 0x6000 + ((Address & 0xf0000) >> 3)) & Memory.SRAMMask];
   case MAP_BWRAM:
      return Memory.BWRAM[(Address & 0x7fff) - 0x6000];
   case MAP_C4:
      return S9xGetC4(Address & 0xffff);
   case MAP_SPC7110_ROM:
      return S9xGetSPC7110Byte(Address);
   case MAP_SPC7110_DRAM:
      return S9xGetSPC7110(0x4800);
   case MAP_OBC_RAM:
      return GetOBC1(Address & 0xffff);
   case MAP_SETA_DSP:
      return S9xGetSetaDSP(Address);
   case MAP_SETA_RISC:
      return S9xGetST018(Address);
   default:
      return OpenBus;
   }
}

uint8_t S9xGetByte(uint32_t Address)
{
   uint32_t block = (Address >> MEMMAP_SHIFT) & MEMMAP_MASK;
   uintptr_t e = S9xReadMap [block];

   if (__builtin_expect(!e, 0))
      return S9xGetByteSlow(Address, Memory.Map [block], block);
   CPU.Cycles += PACKED_CYCLES(e);
   if (e >> PACKED_RAM & 1)
      CPU.WaitAddress = CPU.PCAtOpcodeStart;
   return PACKED_BASE(e) [Address & 0xffff];
}

static uint16_t __attribute__((noinline)) S9xGetWordSlow(uint32_t Address, uint8_t* GetAddress, int32_t block)
{
   if ((Address & 0x0fff) == 0x0fff)
   {
      OpenBus = S9xGetByte(Address);
      return OpenBus | (S9xGetByte(Address + 1) << 8);
   }

   if ((intptr_t) GetAddress != MAP_CPU || !CPU.InDMA)
      CPU.Cycles += (Memory.MemorySpeed [block] << 1);
   if (GetAddress >= (uint8_t*) MAP_LAST)
      return GetAddress [Address & 0xffff] | GetAddress [(Address & 0xffff) + 1] << 8;

   switch ((intptr_t) GetAddress)
   {
   case MAP_PPU:
      return S9xGetPPU(Address & 0xffff) | (S9xGetPPU((Address + 1) & 0xffff) << 8);
   case MAP_CPU:
      return S9xGetCPU(Address & 0xffff) | (S9xGetCPU((Address + 1) & 0xffff) << 8);
   case MAP_DSP:
      return S9xGetDSP(Address & 0xffff) | (S9xGetDSP((Address + 1) & 0xffff) << 8);
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
      /*Address & 0x7FFF - offset into bank
       *Address & 0xFF0000 - bank
       *bank >> 1 | offset = s-ram address, unbound
       *unbound & SRAMMask = Sram offset */
      /* BJ: no FAST_LSB_WORD_ACCESS here, since if Memory.SRAMMask=0x7ff
       * then the high byte doesn't follow the low byte. */
      return *(Memory.SRAM + ((((Address & 0xFF0000) >> 1) | (Address & 0x7FFF)) & Memory.SRAMMask)) | ((*(Memory.SRAM + (((((Address + 1) & 0xFF0000) >> 1) | ((Address + 1) & 0x7FFF)) & Memory.SRAMMask))) << 8);
   case MAP_RONLY_SRAM:
   case MAP_HIROM_SRAM:
      /* BJ: no FAST_LSB_WORD_ACCESS here, since if Memory.SRAMMask=0x7ff
       * then the high byte doesn't follow the low byte. */
      return *(Memory.SRAM + (((Address & 0x7fff) - 0x6000 + ((Address & 0xf0000) >> 3)) & Memory.SRAMMask)) | (*(Memory.SRAM + ((((Address + 1) & 0x7fff) - 0x6000 + (((Address + 1) & 0xf0000) >> 3)) & Memory.SRAMMask)) << 8);
   case MAP_BWRAM:
#ifdef FAST_LSB_WORD_ACCESS
      return *(uint16_t*) (Memory.BWRAM + ((Address & 0x7fff) - 0x6000));
#else
      return *(Memory.BWRAM + ((Address & 0x7fff) - 0x6000)) | (*(Memory.BWRAM + (((Address + 1) & 0x7fff) - 0x6000)) << 8);
#endif
   case MAP_C4:
      return S9xGetC4(Address & 0xffff) | (S9xGetC4((Address + 1) & 0xffff) << 8);
   case MAP_SPC7110_ROM:
      return S9xGetSPC7110Byte(Address) | (S9xGetSPC7110Byte(Address + 1)) << 8;
   case MAP_SPC7110_DRAM:
      return S9xGetSPC7110(0x4800) | (S9xGetSPC7110(0x4800) << 8);
   case MAP_OBC_RAM:
      return GetOBC1(Address & 0xFFFF) | (GetOBC1((Address + 1) & 0xFFFF) << 8);
   case MAP_SETA_DSP:
      return S9xGetSetaDSP(Address) | (S9xGetSetaDSP((Address + 1)) << 8);
   case MAP_SETA_RISC:
      return S9xGetST018(Address) | (S9xGetST018((Address + 1)) << 8);
   default:
      return OpenBus | (OpenBus << 8);
   }
}

uint16_t S9xGetWord(uint32_t Address)
{
   uint32_t block = (Address >> MEMMAP_SHIFT) & MEMMAP_MASK;
   uintptr_t e = S9xReadMap [block];
   uint8_t* GetAddress;

   if (__builtin_expect((Address & 0x0fff) == 0x0fff || !e, 0))
      return S9xGetWordSlow(Address, Memory.Map [block], block);
   CPU.Cycles += PACKED_CYCLES(e) << 1;
   if (e >> PACKED_RAM & 1)
      CPU.WaitAddress = CPU.PCAtOpcodeStart;
   GetAddress = PACKED_BASE(e) + (Address & 0xffff);
#ifdef FAST_LSB_WORD_ACCESS
   return *(uint16_t*) GetAddress;
#else
   return GetAddress [0] | GetAddress [1] << 8;
#endif
}

static void __attribute__((noinline)) S9xSetByteSlow(uint8_t Byte, uint32_t Address, uint8_t* SetAddress, int32_t block)
{
   if ((intptr_t) SetAddress != MAP_CPU || !CPU.InDMA)
      CPU.Cycles += Memory.MemorySpeed [block];
   if (SetAddress >= (uint8_t*) MAP_LAST)
   {
      SetAddress [Address & 0xffff] = Byte;
      return;
   }

   switch ((intptr_t) SetAddress)
   {
   case MAP_PPU:
      S9xSetPPU(Byte, Address & 0xffff);
      return;
   case MAP_CPU:
      S9xSetCPU(Byte, Address & 0xffff);
      return;
   case MAP_DSP:
      S9xSetDSP(Byte, Address & 0xffff);
      return;
   case MAP_LOROM_SRAM:
      if (Memory.SRAMMask)
      {
         *(Memory.SRAM + ((((Address & 0xFF0000) >> 1) | (Address & 0x7FFF)) & Memory.SRAMMask)) = Byte;
         CPU.SRAMModified = true;
      }
      return;
   case MAP_HIROM_SRAM:
      if (Memory.SRAMMask)
      {
         *(Memory.SRAM + (((Address & 0x7fff) - 0x6000 + ((Address & 0xf0000) >> 3)) & Memory.SRAMMask)) = Byte;
         CPU.SRAMModified = true;
      }
      return;
   case MAP_BWRAM:
      *(Memory.BWRAM + ((Address & 0x7fff) - 0x6000)) = Byte;
      CPU.SRAMModified = true;
      return;
   case MAP_SA1RAM:
      *(Memory.SRAM + (Address & 0xffff)) = Byte;
      SA1.Executing = !SA1.Waiting;
      break;
   case MAP_C4:
      S9xSetC4(Byte, Address & 0xffff);
      return;
   case MAP_OBC_RAM:
      SetOBC1(Byte, Address & 0xFFFF);
      return;
   case MAP_SETA_DSP:
      S9xSetSetaDSP(Byte, Address);
      return;
   case MAP_SETA_RISC:
      S9xSetST018(Byte, Address);
      return;
   default:
      return;
   }
}

void S9xSetByte(uint8_t Byte, uint32_t Address)
{
   uint32_t block = (Address >> MEMMAP_SHIFT) & MEMMAP_MASK;
   uintptr_t e = S9xWriteMap [block];
   uint8_t* SetAddress;

   CPU.WaitAddress = NULL;
   if (__builtin_expect(!e, 0))
   {
      S9xSetByteSlow(Byte, Address, Memory.WriteMap [block], block);
      return;
   }
   CPU.Cycles += PACKED_CYCLES(e);
   SetAddress = PACKED_BASE(e) + (Address & 0xffff);
   if (Settings.SA1)
      SA1Written(SetAddress);
   *SetAddress = Byte;
}

static void __attribute__((noinline)) S9xSetWordSlow(uint16_t Word, uint32_t Address, uint8_t* SetAddress, int32_t block)
{
   if ((Address & 0x0fff) == 0x0fff)
   {
      S9xSetByte(Word & 0x00ff, Address);
      S9xSetByte(Word >> 8, Address + 1);
      return;
   }

   CPU.WaitAddress = NULL;
   if ((intptr_t) SetAddress != MAP_CPU || !CPU.InDMA)
      CPU.Cycles += Memory.MemorySpeed [block] << 1;
   if (SetAddress >= (uint8_t*) MAP_LAST)
   {
      SetAddress [Address & 0xffff] = (uint8_t) Word;
      SetAddress [(Address & 0xffff) + 1] = Word >> 8;
      return;
   }

   switch ((intptr_t) SetAddress)
   {
   case MAP_PPU:
      S9xSetPPU((uint8_t) Word, Address & 0xffff);
      S9xSetPPU(Word >> 8, (Address & 0xffff) + 1);
      return;
   case MAP_CPU:
      S9xSetCPU((uint8_t) Word, Address & 0xffff);
      S9xSetCPU(Word >> 8, (Address & 0xffff) + 1);
      return;
   case MAP_DSP:
      S9xSetDSP((uint8_t) Word, Address & 0xffff);
      S9xSetDSP(Word >> 8, (Address & 0xffff) + 1);
      return;
   case MAP_LOROM_SRAM:
      if (Memory.SRAMMask)
      {
         /* BJ: no FAST_LSB_WORD_ACCESS here, since if Memory.SRAMMask=0x7ff
          * then the high byte doesn't follow the low byte. */
         *(Memory.SRAM + ((((Address & 0xFF0000) >> 1) | (Address & 0x7FFF)) & Memory.SRAMMask)) = (uint8_t) Word;
         *(Memory.SRAM + (((((Address + 1) & 0xFF0000) >> 1) | ((Address + 1) & 0x7FFF))& Memory.SRAMMask)) = Word >> 8;
         CPU.SRAMModified = true;
      }
      return;
   case MAP_HIROM_SRAM:
      if (Memory.SRAMMask)
      {
         /* BJ: no FAST_LSB_WORD_ACCESS here, since if Memory.SRAMMask=0x7ff
          * then the high byte doesn't follow the low byte. */
         *(Memory.SRAM + (((((Address & 0x7fff) - 0x6000) + ((Address & 0xf0000) >> 3)) & Memory.SRAMMask))) = (uint8_t) Word;
         *(Memory.SRAM + ((((((Address + 1) & 0x7fff) - 0x6000) + (((Address + 1) & 0xf0000) >> 3)) & Memory.SRAMMask))) = (uint8_t)(Word >> 8);
         CPU.SRAMModified = true;
      }
      return;
   case MAP_BWRAM:
#ifdef FAST_LSB_WORD_ACCESS
      *(uint16_t*)(Memory.BWRAM + ((Address & 0x7fff) - 0x6000)) = Word;
#else
      *(Memory.BWRAM + ((Address & 0x7fff) - 0x6000)) = (uint8_t) Word;
      *(Memory.BWRAM + (((Address + 1) & 0x7fff) - 0x6000)) = (uint8_t) (Word >> 8);
#endif
      CPU.SRAMModified = true;
      return;
   case MAP_SA1RAM:
      *(Memory.SRAM + (Address & 0xffff)) = (uint8_t) Word;
      *(Memory.SRAM + ((Address + 1) & 0xffff)) = (uint8_t)(Word >> 8);
      SA1.Executing = !SA1.Waiting;
      break;
   case MAP_C4:
      S9xSetC4(Word & 0xff, Address & 0xffff);
      S9xSetC4((uint8_t)(Word >> 8), (Address + 1) & 0xffff);
      return;
   case MAP_OBC_RAM:
      SetOBC1(Word & 0xff, Address & 0xFFFF);
      SetOBC1((uint8_t)(Word >> 8), (Address + 1) & 0xffff);
      return;
   case MAP_SETA_DSP:
      S9xSetSetaDSP(Word & 0xff, Address);
      S9xSetSetaDSP((uint8_t)(Word >> 8), (Address + 1));
      return;
   case MAP_SETA_RISC:
      S9xSetST018(Word & 0xff, Address);
      S9xSetST018((uint8_t)(Word >> 8), (Address + 1));
      return;
   default:
      return;
   }
}

void S9xSetWord(uint16_t Word, uint32_t Address)
{
   uint32_t block = (Address >> MEMMAP_SHIFT) & MEMMAP_MASK;
   uintptr_t e = S9xWriteMap [block];
   uint8_t* SetAddress;

   if (__builtin_expect((Address & 0x0fff) == 0x0fff || !e, 0))
   {
      S9xSetWordSlow(Word, Address, Memory.WriteMap [block], block);
      return;
   }
   CPU.WaitAddress = NULL;
   CPU.Cycles += PACKED_CYCLES(e) << 1;
   SetAddress = PACKED_BASE(e) + (Address & 0xffff);
   if (Settings.SA1)
      SA1Written(SetAddress);
#ifdef FAST_LSB_WORD_ACCESS
   *(uint16_t*) SetAddress = Word;
#else
   SetAddress [0] = (uint8_t) Word;
   SetAddress [1] = Word >> 8;
#endif
}

uint8_t* GetBasePointer(uint32_t Address)
{
   uint8_t* GetAddress = Memory.Map [(Address >> MEMMAP_SHIFT) & MEMMAP_MASK];
   if (GetAddress >= (uint8_t*) MAP_LAST)
      return GetAddress;
   if (Settings.SPC7110 && ((Address & 0x7FFFFF) == 0x4800))
      return s7r.bank50;
   switch ((intptr_t) GetAddress)
   {
   case MAP_SPC7110_DRAM:
      return s7r.bank50;
   case MAP_SPC7110_ROM:
      return Get7110BasePtr(Address);
   case MAP_PPU: /*just a guess, but it looks like this should match the CPU as a source. */
   case MAP_CPU: /*fixes Ogre Battle's green lines */
   case MAP_OBC_RAM:
      return Memory.FillRAM;
   case MAP_DSP:
      return Memory.FillRAM - 0x6000;
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
   case MAP_SETA_DSP:
      return Memory.SRAM;
   case MAP_BWRAM:
      return Memory.BWRAM - 0x6000;
   case MAP_HIROM_SRAM:
      return Memory.SRAM - 0x6000;
   case MAP_C4:
      return Memory.C4RAM - 0x6000;
   default:
      return NULL;
   }
}

uint8_t* S9xGetMemPointer(uint32_t Address)
{
   uint8_t* GetAddress = Memory.Map [(Address >> MEMMAP_SHIFT) & MEMMAP_MASK];
   if (GetAddress >= (uint8_t*) MAP_LAST)
      return GetAddress + (Address & 0xffff);

   if (Settings.SPC7110 && ((Address & 0x7FFFFF) == 0x4800))
      return s7r.bank50;

   switch ((intptr_t) GetAddress)
   {
   case MAP_SPC7110_DRAM:
      return &s7r.bank50[Address & 0xffff];
   case MAP_PPU:
      return Memory.FillRAM + (Address & 0xffff);
   case MAP_CPU:
      return Memory.FillRAM + (Address & 0xffff);
   case MAP_DSP:
      return Memory.FillRAM - 0x6000 + (Address & 0xffff);
   case MAP_SA1RAM:
   case MAP_LOROM_SRAM:
      return Memory.SRAM + (Address & 0xffff);
   case MAP_BWRAM:
      return Memory.BWRAM - 0x6000 + (Address & 0xffff);
   case MAP_HIROM_SRAM:
      return Memory.SRAM - 0x6000 + (Address & 0xffff);
   case MAP_C4:
      return Memory.C4RAM - 0x6000 + (Address & 0xffff);
   case MAP_OBC_RAM:
      return GetMemPointerOBC1(Address);
   case MAP_SETA_DSP:
      return Memory.SRAM + ((Address & 0xffff) & Memory.SRAMMask);
   default:
      return NULL;
   }
}

void S9xSetPCBase(uint32_t Address)
{
   uint32_t block = (Address >> MEMMAP_SHIFT) & MEMMAP_MASK;
   uintptr_t e = S9xReadMap [block];
   uint8_t* GetAddress;

   if (__builtin_expect(e != 0, 1))
   {
      CPU.MemSpeed = PACKED_CYCLES(e);
      CPU.MemSpeedx2 = CPU.MemSpeed << 1;
      CPU.PCBase = PACKED_BASE(e);
      CPU.PC = CPU.PCBase + (Address & 0xffff);
      return;
   }
   GetAddress = Memory.Map [block];
   CPU.MemSpeed = Memory.MemorySpeed [block];
   CPU.MemSpeedx2 = CPU.MemSpeed << 1;

   if (GetAddress >= (uint8_t*) MAP_LAST)
      CPU.PCBase = GetAddress;
   else
   {
      switch ((intptr_t) GetAddress)
      {
      case MAP_PPU:
      case MAP_CPU:
         CPU.PCBase = Memory.FillRAM;
         break;
      case MAP_DSP:
         CPU.PCBase = Memory.FillRAM - 0x6000;
         break;
      case MAP_BWRAM:
         CPU.PCBase = Memory.BWRAM - 0x6000;
         break;
      case MAP_HIROM_SRAM:
         CPU.PCBase = Memory.SRAM - 0x6000;
         break;
      case MAP_C4:
         CPU.PCBase = Memory.C4RAM - 0x6000;
         break;
      default:
         CPU.PCBase = Memory.SRAM;
         break;
      }
   }

   CPU.PC = CPU.PCBase + (Address & 0xffff);
}
