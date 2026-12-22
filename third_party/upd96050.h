// license:BSD-3-Clause
// copyright-holders:R. Belmont,byuu
// (MAME's uPD7725/uPD96050, the ST010, as Japhei's Storm Blade port made it standalone: THIRD_PARTY_NOTICES.md)
// Standalone port of MAME's NEC uPD7725/uPD96050 DSP core (BSD-3-Clause, R. Belmont, Kris Bleakley) for the ST010 on Storm Blade.
#pragma once
#include <cstdint>
#include <cstring>
template<typename T> static inline T bitswap(T v, int b7,int b6,int b5,int b4,int b3,int b2,int b1,int b0){return (T)((((v>>b7)&1)<<7)|(((v>>b6)&1)<<6)|(((v>>b5)&1)<<5)|(((v>>b4)&1)<<4)|(((v>>b3)&1)<<3)|(((v>>b2)&1)<<2)|(((v>>b1)&1)<<1)|((v>>b0)&1));}
static inline uint16_t swapendian_int16(uint16_t v){return (uint16_t)((v<<8)|(v>>8));}
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef int16_t s16; typedef int32_t s32; typedef uint64_t u64; typedef int64_t s64;
class necdsp_core {
public:
  necdsp_core(const u8 *prg, const u8 *data) : m_prg(prg), m_datarom(data) { start(); reset(); }
  void start(); void reset(); void run(int cycles);
  u8 snesdsp_read(bool mode); void snesdsp_write(bool mode, u8 data);
  u16 dataram_r(u16 a) { return dataRAM[a]; } void dataram_w(u16 a, u16 v) { dataRAM[a] = v; }
  const u8 *m_prg, *m_datarom; int m_icount = 0;
void execute_run();
uint16_t dataRAM[2048];

public:
	struct Flag
	{
		bool s1, s0, c, z, ov1, ov0;

		inline operator unsigned() const
		{
			return (s1 << 5) + (s0 << 4) + (c << 3) + (z << 2) + (ov1 << 1) + (ov0 << 0);
		}

		inline unsigned operator=(unsigned d)
		{
			s1 = d & 0x20; s0 = d & 0x10; c = d & 0x08; z = d & 0x04; ov1 = d & 0x02; ov0 = d & 0x01;
			return d;
		}
	};

	struct Status
	{
		bool rqm, usf1, usf0, drs, dma, drc, soc, sic, ei, p1, p0;

		inline operator unsigned() const
		{
			return (rqm << 15) + (usf1 << 14) + (usf0 << 13) + (drs << 12)
				+ (dma << 11) + (drc  << 10) + (soc  <<  9) + (sic <<  8)
				+ (ei  <<  7) + (p1   <<  1) + (p0   <<  0);
		}

		inline unsigned operator=(unsigned d)
		{
			rqm = d & 0x8000; usf1 = d & 0x4000; usf0 = d & 0x2000; drs = d & 0x1000;
			dma = d & 0x0800; drc  = d & 0x0400; soc  = d & 0x0200; sic = d & 0x0100;
			ei  = d & 0x0080; p1   = d & 0x0002; p0   = d & 0x0001;
			return d;
		}
	};

	struct Regs
	{
		uint16_t pc;          //program counter
		uint16_t stack[16];   //LIFO
		uint16_t rp;          //ROM pointer
		uint16_t dp;          //data pointer
		uint8_t  sp;          //stack pointer
		int16_t  k;
		int16_t  l;
		int16_t  m;
		int16_t  n;
		int16_t  a;         //accumulator
		int16_t  b;         //accumulator
		Flag  flaga;
		Flag  flagb;
		uint16_t tr;        //temporary register
		uint16_t trb;       //temporary register
		Status sr;        //status register
		uint16_t dr;        //data register
		uint16_t si;
		uint16_t so;
		uint16_t idb;
		bool siack;         // Serial in ACK
		bool soack;         // Serial out ACK
	} regs;

	void exec_op(uint32_t opcode);
	void exec_rt(uint32_t opcode);
	void exec_jp(uint32_t opcode);
	void exec_ld(uint32_t opcode);

	
	bool m_irq; // old irq line state, for detecting rising edges.
	// m_irq_firing: if an irq has fired; 0 = not fired or has already finished firing
	// 1 = next opcode is the first half of int firing 'NOP'
	// 2 = next opcode is the second half of int firing 'CALL 0100'
	int m_irq_firing;
	
	
	

protected:
	
	//
	//
	//
	//
	//
	
	
	//
	//
	//

};
