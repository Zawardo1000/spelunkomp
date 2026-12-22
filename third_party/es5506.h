// license:BSD-3-Clause
// copyright-holders:Aaron Giles
// (MAME's ES5506, as Japhei's Storm Blade port made it standalone: THIRD_PARTY_NOTICES.md)
// Standalone port of MAME's Ensoniq ES5506 (BSD-3-Clause, Aaron Giles) for the Storm Blade PC port.
#pragma once
#include <cstdint>
#include <vector>
#include <functional>
typedef uint8_t u8; typedef uint16_t u16; typedef uint32_t u32; typedef uint64_t u64; typedef int8_t s8; typedef int16_t s16; typedef int32_t s32; typedef int64_t s64; typedef u32 offs_t;
namespace util { template<typename T> static inline T sext(T v, int bits) { return (T)((int64_t)((uint64_t)v << (64 - bits)) >> (64 - bits)); } }
class es5506_core {
public:
  es5506_core(const u8 *rom, u32 bytes, u32 clock, int channels);
  u8 read(offs_t offset); void write(offs_t offset, u8 data);
  void generate(s32 *out /* 2*channels per sample */, int n);
  int sample_rate() const { return m_sample_rate; }
  std::function<void()> sync;
  int irq_line = 0;
  const u8 *m_rom; u32 m_romwords; const u8 *m_rom1 = nullptr;

	enum {
		LP3 = 1,
		LP4 = 2,
		LP_MASK = LP3 | LP4
	};

	// constants for volumes
	const s8 VOLUME_ACC_BIT = 20;

	// constants for address
	const s8 ADDRESS_FRAC_BIT = 11;

	// struct describing a single playing voice
	struct es550x_voice
	{
		es550x_voice() { }

		// external state
		u32      control   = 0;          // control register
		u64      freqcount = 0;          // frequency count register
		u64      start     = 0;          // start register
		u32      lvol      = 0;          // left volume register
		u64      end       = 0;          // end register
		u32      lvramp    = 0;          // left volume ramp register
		u64      accum     = 0;          // accumulator register
		u32      rvol      = 0;          // right volume register
		u32      rvramp    = 0;          // right volume ramp register
		u32      ecount    = 0;          // envelope count register
		u32      k2        = 0;          // k2 register
		u32      k2ramp    = 0;          // k2 ramp register
		u32      k1        = 0;          // k1 register
		u32      k1ramp    = 0;          // k1 ramp register
		s32      o4n1      = 0;          // filter storage O4(n-1)
		s32      o3n1      = 0;          // filter storage O3(n-1)
		s32      o3n2      = 0;          // filter storage O3(n-2)
		s32      o2n1      = 0;          // filter storage O2(n-1)
		s32      o2n2      = 0;          // filter storage O2(n-2)
		s32      o1n1      = 0;          // filter storage O1(n-1)
		u64      exbank    = 0;          // external address bank

		// internal state
		u8       index      = 0;         // index of this voice
		u8       filtcount  = 0;         // filter count
	};

	

	// device-levels
	
	
	
	

	// sound stream updates
	

	void update_irq_state();
	void update_internal_irq_state();
	void compute_tables(u32 total_volume_bit = 16, u32 exponent_bit = 4, u32 mantissa_bit = 8);
	void get_accum_mask(u32 address_integer = 21, u32 address_frac = 11);

	
	
	

	template<typename T, typename U> inline T lshift_signed(T val, U shift) { return (shift >= 0) ? val << shift : val >> (-shift); }
	template<typename T, typename U> inline T rshift_signed(T val, U shift) { return (shift >= 0) ? val >> shift : val << (-shift); }

	inline u64 get_volume(u32 volume) { return m_volume_lookup[rshift_signed<u32, s8>(volume, m_volume_shift)]; }

	inline u64 get_address_acc_shifted_val(u64 val, int bias = 0) { return lshift_signed<u64, s8>(val, m_address_acc_shift - bias); }
	inline u64 get_address_acc_res(u64 val, int bias = 0) { return rshift_signed<u64, s8>(val, m_address_acc_shift - bias); }
	inline u64 get_integer_addr(u64 accum, s32 bias = 0) { return ((accum + (bias << ADDRESS_FRAC_BIT)) & m_address_acc_mask) >> ADDRESS_FRAC_BIT; }

	inline s64 get_sample(s32 sample, u32 volume) { return rshift_signed<s64, s8>(sample * get_volume(volume), m_volume_acc_shift); }

	inline s32 interpolate(s32 sample1, s32 sample2, u64 accum);
	inline void apply_filters(es550x_voice *voice, s32 &sample);
	
	
	
	void generate_ulaw(es550x_voice *voice, s32 *dest);
	void generate_pcm(es550x_voice *voice, s32 *dest);
	inline void generate_irq(es550x_voice *voice, int v);
	

	inline void update_index(es550x_voice *voice) { m_voice_index = voice->index; }
	
	// internal state
	
	int           m_sample_rate;          // current sample rate
	u32           m_master_clock;         // master clock frequency
	s8            m_address_acc_shift;    // right shift accumulator for generate integer address
	u64           m_address_acc_mask;     // accumulator mask

	s8            m_volume_shift;         // right shift volume for generate integer volume
	s64           m_volume_acc_shift;     // right shift output for output normalizing

	u8            m_current_page;         // current register page
	u8            m_active_voices;        // number of active voices
	u16           m_mode;                 // MODE register
	u8            m_irqv;                 // IRQV register
	u32           m_voice_index;          // current voice index value

	es550x_voice  m_voice[32];            // the 32 voices

	std::vector<s16> m_ulaw_lookup;
	std::vector<u32> m_volume_lookup;



	             // memory region where the sample ROM lives
	             // memory region where the sample ROM lives
	             // memory region where the sample ROM lives
	             // memory region where the sample ROM lives
	int m_channels;                               // number of output channels: 1 .. 6
	                    // irq callback
	                  // input port read
	       // callback for when sample rate is changed

	// device-levels
	
	

	// device_memory_interface configuration
	

	
	
	
	

	const s8 VOLUME_BIT_ES5506 = 16;
	const s8 ADDRESS_INTEGER_BIT_ES5506 = 21;
	const s8 ADDRESS_FRAC_BIT_ES5506 = 11;

	inline u32 get_bank(u32 control) { return (control >> 14) & 3; }
	inline u32 get_ca(u32 control) { return (control >> 10) & 7; }
	inline u32 get_lp(u32 control) { return (control >> 8) & LP_MASK; }

	void update_envelopes(es550x_voice *voice);
	void check_for_end_forward(es550x_voice *voice, u64 &accum);
	void check_for_end_reverse(es550x_voice *voice, u64 &accum);
	void generate_samples(s32 *out, int n);

	inline u16 read_sample(es550x_voice *voice, offs_t addr) { update_index(voice); u32 bank = get_bank(voice->control); const u8 *r = bank == 0 ? m_rom : bank == 1 ? m_rom1 : nullptr; if (!r || addr >= m_romwords) return 0; return (u16)((r[addr * 2] << 8) | r[addr * 2 + 1]); }

public: // (spelunkomp: public, for the save states; was private)
	inline void reg_write_low(es550x_voice *voice, offs_t offset, u32 data);
	inline void reg_write_high(es550x_voice *voice, offs_t offset, u32 data);
	inline void reg_write_test(es550x_voice *voice, offs_t offset, u32 data);
	inline u32 reg_read_low(es550x_voice *voice, offs_t offset);
	inline u32 reg_read_high(es550x_voice *voice, offs_t offset);
	inline u32 reg_read_test(es550x_voice *voice, offs_t offset);

	

	// ES5506 specific registers
	u32      m_write_latch;            // currently accumulated data for write
	u32      m_read_latch;             // currently accumulated data for read
	u8       m_wst;                    // W_ST register
	u8       m_wend;                   // W_END register
	u8       m_lrend;                  // LR_END register

};
