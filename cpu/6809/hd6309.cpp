//
// hd6309.cpp
// Hitachi HD6309 emulation: mc6809 superset.
// (C) R.P.Bellis 2026 -
// vim: ts=8 sw=8 noet:
//

#include <cstdio>
#include <algorithm>

#include "hd6309.h"

hd6309::hd6309()
{
	// V is initialized once at power-on and preserved across reset
	v = 0xffff;
}

hd6309::~hd6309()
{
}

void hd6309::reset()
{
	w = 0;
	md.value = 0;	// emulation mode after reset; no traps pending

	mc6809::reset();
}

void hd6309::print_regs()
{
	mc6809::print_regs();
	fprintf(stderr, " E:%02X F:%02X W:%04X V:%04X MD:%02X\r\n",
		e, f, w, v, md.value);
}

Word& hd6309::wordrefreg(int r)
{
	switch (r) {
		case 6: return w;
		case 7: return v;
	}
	return mc6809::wordrefreg(r);
}

Byte& hd6309::byterefreg(int r)
{
	switch (r) {
		case 12: case 13:
			// 0 register: reads as 0, writes discarded
			zero_byte = 0;
			return zero_byte;
		case 14: return e;
		case 15: return f;
	}
	return mc6809::byterefreg(r);
}

// TFR/EXG postbyte size classification: bit 3 of each 4-bit code
// distinguishes 16-bit registers (bit clear) from 8-bit (bit set).
static inline bool is_word_code(int r)
{
	return (r & 0x08) == 0;
}

// Byte position of each 8-bit register within the virtual 16-bit slot
// used by mismatched-size TFR/EXG. A, DP and E live in the high byte;
// B, CC and F live in the low byte. The "0" codes ($C/$D) discard
// writes and the position is irrelevant.
static inline bool is_high_byte_reg(int code)
{
	switch (code) {
		case  8: return true;	// A
		case 11: return true;	// DP
		case 14: return true;	// E
	}
	return false;			// B, CC, F (and the don't-care zeroes)
}

void hd6309::tfr()
{
	insn = "TFR";
	Byte post = fetch_operand();
	int r1 = (post & 0xf0) >> 4;
	int r2 = (post & 0x0f);

	bool w1 = is_word_code(r1);
	bool w2 = is_word_code(r2);

	if (w1 && w2) {
		wordrefreg(r2) = wordrefreg(r1);
	} else if (!w1 && !w2) {
		byterefreg(r2) = byterefreg(r1);
	} else if (w1 && !w2) {
		// 16 -> 8: destination takes the byte from its own native
		// position within the 16-bit source (A/DP/E = high byte,
		// B/CC/F = low byte).
		Word src = wordrefreg(r1);
		byterefreg(r2) = is_high_byte_reg(r2)
			? (Byte)(src >> 8)
			: (Byte)(src & 0xff);
	} else {
		// 8 -> 16: source byte is duplicated into both halves of the
		// 16-bit destination.
		Byte src = byterefreg(r1);
		wordrefreg(r2) = ((Word)src << 8) | src;
	}

	cycles += 4;
}

void hd6309::exg()
{
	insn = "EXG";
	Byte post = fetch_operand();
	int r1 = (post & 0xf0) >> 4;
	int r2 = (post & 0x0f);

	bool w1 = is_word_code(r1);
	bool w2 = is_word_code(r2);

	if (w1 && w2) {
		std::swap(wordrefreg(r1), wordrefreg(r2));
	} else if (!w1 && !w2) {
		std::swap(byterefreg(r1), byterefreg(r2));
	} else {
		// Mismatched-size EXG. Snapshot both sides, then write each
		// back using the same rules as the mismatched TFR: the 16-bit
		// side receives the byte duplicated into both halves; the
		// 8-bit side receives the byte from its own native position
		// within the 16-bit value.
		int wcode = w1 ? r1 : r2;
		int bcode = w1 ? r2 : r1;
		Word wval = wordrefreg(wcode);
		Byte bval = byterefreg(bcode);
		wordrefreg(wcode) = ((Word)bval << 8) | bval;
		byterefreg(bcode) = is_high_byte_reg(bcode)
			? (Byte)(wval >> 8)
			: (Byte)(wval & 0xff);
	}

	cycles += 8;
}

//----------------------------------------------------------------------------
// Instruction dispatch — handle 6309-specific opcodes, delegate the rest.
//----------------------------------------------------------------------------

void hd6309::execute_instruction()
{
	unsigned cycles_before = cycles;

	switch (ir) {
		// LDE / LDF / LDW / LDQ
		case 0x1186: case 0x1196: case 0x11a6: case 0x11b6:
			lde(); break;
		case 0x11c6: case 0x11d6: case 0x11e6: case 0x11f6:
			ldf(); break;
		case 0x1086: case 0x1096: case 0x10a6: case 0x10b6:
			ldw(); break;
		case 0x00cd: case 0x10dc: case 0x10ec: case 0x10fc:
			// $CD is a no-prefix 1-byte opcode + 32-bit immediate
			ldq(); break;

		// STE / STF / STW / STQ (no immediate forms)
		case 0x1197: case 0x11a7: case 0x11b7:
			ste(); break;
		case 0x11d7: case 0x11e7: case 0x11f7:
			stf(); break;
		case 0x1097: case 0x10a7: case 0x10b7:
			stw(); break;
		case 0x10dd: case 0x10ed: case 0x10fd:
			stq(); break;

		// ADDE / ADDF / ADDW
		case 0x118b: case 0x119b: case 0x11ab: case 0x11bb:
			adde(); break;
		case 0x11cb: case 0x11db: case 0x11eb: case 0x11fb:
			addf(); break;
		case 0x108b: case 0x109b: case 0x10ab: case 0x10bb:
			addw(); break;

		// SUBE / SUBF / SUBW
		case 0x1180: case 0x1190: case 0x11a0: case 0x11b0:
			sube(); break;
		case 0x11c0: case 0x11d0: case 0x11e0: case 0x11f0:
			subf(); break;
		case 0x1080: case 0x1090: case 0x10a0: case 0x10b0:
			subw(); break;

		// CMPE / CMPF / CMPW
		case 0x1181: case 0x1191: case 0x11a1: case 0x11b1:
			cmpe(); break;
		case 0x11c1: case 0x11d1: case 0x11e1: case 0x11f1:
			cmpf(); break;
		case 0x1081: case 0x1091: case 0x10a1: case 0x10b1:
			cmpw(); break;

		// INC / DEC / NEG / COM / TST / CLR on accumulators
		case 0x104c: incd(); break;
		case 0x114c: ince(); break;
		case 0x115c: incf(); break;
		case 0x105c: incw(); break;

		case 0x104a: decd(); break;
		case 0x114a: dece(); break;
		case 0x115a: decf(); break;
		case 0x105a: decw(); break;

		case 0x1040: negd(); break;

		case 0x1043: comd(); break;
		case 0x1143: come(); break;
		case 0x1153: comf(); break;
		case 0x1053: comw(); break;

		case 0x104d: tstd(); break;
		case 0x114d: tste(); break;
		case 0x115d: tstf(); break;
		case 0x105d: tstw(); break;

		case 0x104f: clrd(); break;
		case 0x114f: clre(); break;
		case 0x115f: clrf(); break;
		case 0x105f: clrw(); break;

		// Shifts and rotates on D (ASLD/LSLD share opcode)
		case 0x1047: asrd(); break;
		case 0x1044: lsrd(); break;
		case 0x1048: asld(); break;
		case 0x1049: rold(); break;
		case 0x1046: rord(); break;

		// Shifts and rotates on W (ASLW/LSLW share opcode)
		case 0x1057: asrw(); break;
		case 0x1054: lsrw(); break;
		case 0x1058: aslw(); break;
		case 0x1059: rolw(); break;
		case 0x1056: rorw(); break;

		// Sign-extend W into Q
		case 0x0014: sexw(); break;

		// Push/pull W on the S and U stacks
		case 0x1038: pshsw(); break;
		case 0x1039: pulsw(); break;
		case 0x103a: pshuw(); break;
		case 0x103b: puluw(); break;

		// Inter-register ALU ops
		case 0x1030: addr(); break;
		case 0x1031: adcr(); break;
		case 0x1032: subr(); break;
		case 0x1033: sbcr(); break;
		case 0x1034: andr(); break;
		case 0x1035: orr();  break;
		case 0x1036: eorr(); break;
		case 0x1037: cmpr(); break;

		// In-memory bit logic. The base class treats some of these
		// opcodes (e.g. $0B, $62, $6B) as undocumented NMOS variants
		// of DEC/COM/etc.; on the 6309 they are AIM/OIM/EIM/TIM and
		// must be caught here before falling through to mc6809.
		case 0x0001: case 0x0061: case 0x0071:
			oim(); break;
		case 0x0002: case 0x0062: case 0x0072:
			aim(); break;
		case 0x0005: case 0x0065: case 0x0075:
			eim(); break;
		case 0x000b: case 0x006b: case 0x007b:
			tim(); break;

		// Multiply and divide
		case 0x118f: case 0x119f: case 0x11af: case 0x11bf:
			muld(); break;
		case 0x118d: case 0x119d: case 0x11ad: case 0x11bd:
			divd(); break;
		case 0x118e: case 0x119e: case 0x11ae: case 0x11be:
			divq(); break;

		// Block transfer (interruptible: one byte per dispatch)
		case 0x1138: case 0x1139: case 0x113a: case 0x113b:
			tfm(); break;

		// CC/memory single-bit transfers (BAND/BIAND/BOR/BIOR/BEOR/
		// BIEOR/LDBT/STBT) — all share postbyte format and dispatch.
		case 0x1130: case 0x1131: case 0x1132: case 0x1133:
		case 0x1134: case 0x1135: case 0x1136: case 0x1137:
			bit_transfer(); break;

		// MD register access
		case 0x113c: bitmd(); break;
		case 0x113d: ldmd(); break;

		default:
			mc6809::execute_instruction();
			break;
	}

	apply_cycle_corrections(cycles_before);
}

//----------------------------------------------------------------------------
// Cycle-count correction. After the dispatcher above has run (and the
// base helpers have implicitly accumulated cycles via read/write/fetch
// plus their own explicit cycles += N), override the count for opcodes
// whose totals don't match the HD6309 spec.
//
// We use the per-opcode (emul, native) targets from Sock's cycle chart
// at www.6809.org.uk. Where the spec is variable ("X+" for indexed
// mode), this pass leaves the existing accounting alone — the variable
// part is correct because fetch_effective_address already added it.
//
// Opcodes not listed here use whatever the dispatcher accumulated.
//----------------------------------------------------------------------------

void hd6309::apply_cycle_corrections(unsigned cycles_before)
{
	int target_emul = -1;
	int target_native = -1;

	switch (ir) {
		// SEXW (single-byte $14): 4/4
		case 0x0014:
			target_emul = 4;
			target_native = 4;
			break;

		// EXG: 8/5 (mc6809 emul is correct, native needs -3)
		case 0x001e:
			target_emul = 8;
			target_native = 5;
			break;

		// TFR: 6/4 (mc6809 emul is correct, native needs -2)
		case 0x001f:
			target_emul = 6;
			target_native = 4;
			break;

		// R-form ALU: 4/4 (same in both modes)
		case 0x1030: case 0x1031: case 0x1032: case 0x1033:
		case 0x1034: case 0x1035: case 0x1036: case 0x1037:
			target_emul = 4;
			target_native = 4;
			break;

		// PSHSW / PULSW / PSHUW / PULUW: 6/6
		case 0x1038: case 0x1039: case 0x103a: case 0x103b:
			target_emul = 6;
			target_native = 6;
			break;

		// BITMD: 4/4
		case 0x113c:
			target_emul = 4;
			target_native = 4;
			break;

		// LDMD: 5/5
		case 0x113d:
			target_emul = 5;
			target_native = 5;
			break;

		// MULD (immediate / direct / extended; indexed left alone)
		case 0x118f:
			target_emul = 28;
			target_native = 28;
			break;
		case 0x119f:
			target_emul = 30;
			target_native = 29;
			break;
		case 0x11bf:
			target_emul = 31;
			target_native = 30;
			break;

		// DIVD (immediate / direct / extended; indexed left alone)
		case 0x118d:
			target_emul = 25;
			target_native = 25;
			break;
		case 0x119d:
			target_emul = 27;
			target_native = 26;
			break;
		case 0x11bd:
			target_emul = 28;
			target_native = 27;
			break;

		// DIVQ (immediate / direct / extended; indexed left alone)
		case 0x118e:
			target_emul = 34;
			target_native = 34;
			break;
		case 0x119e:
			target_emul = 36;
			target_native = 35;
			break;
		case 0x11be:
			target_emul = 37;
			target_native = 36;
			break;

		// BAND / BIAND / BOR / BIOR / BEOR / BIEOR / LDBT: 7/6
		case 0x1130: case 0x1131: case 0x1132: case 0x1133:
		case 0x1134: case 0x1135: case 0x1136:
			target_emul = 7;
			target_native = 6;
			break;

		// STBT: 8/7
		case 0x1137:
			target_emul = 8;
			target_native = 7;
			break;

		// AIM / OIM / EIM (direct = 6/6, extended = 7/7; indexed
		// variable, left alone)
		case 0x0001: case 0x0002: case 0x0005:
			target_emul = 6;
			target_native = 6;
			break;
		case 0x0071: case 0x0072: case 0x0075:
			target_emul = 7;
			target_native = 7;
			break;

		// TIM (direct = 6/6, extended = 5/5; indexed variable)
		case 0x000b:
			target_emul = 6;
			target_native = 6;
			break;
		case 0x007b:
			target_emul = 5;
			target_native = 5;
			break;

		// LDE / STE (E is the high half of W; 8-bit ops):
		// imm=3/3, dir=5/4, ext=6/5; indexed variable.
		// LDE has immediate; STE doesn't.
		case 0x1186:		// LDE imm
			target_emul = 3;
			target_native = 3;
			break;
		case 0x1196:		// LDE dir
		case 0x1197:		// STE dir
			target_emul = 5;
			target_native = 4;
			break;
		case 0x11b6:		// LDE ext
		case 0x11b7:		// STE ext
			target_emul = 6;
			target_native = 5;
			break;

		// LDF / STF: same pattern as LDE/STE
		case 0x11c6:		// LDF imm
			target_emul = 3;
			target_native = 3;
			break;
		case 0x11d6:		// LDF dir
		case 0x11d7:		// STF dir
			target_emul = 5;
			target_native = 4;
			break;
		case 0x11f6:		// LDF ext
		case 0x11f7:		// STF ext
			target_emul = 6;
			target_native = 5;
			break;

		// LDW / STW: imm=4/4, dir=6/5, ext=7/6
		case 0x1086:		// LDW imm
			target_emul = 4;
			target_native = 4;
			break;
		case 0x1096:		// LDW dir
		case 0x1097:		// STW dir
			target_emul = 6;
			target_native = 5;
			break;
		case 0x10b6:		// LDW ext
		case 0x10b7:		// STW ext
			target_emul = 7;
			target_native = 6;
			break;

		// LDQ / STQ: 32-bit. LDQ imm uses a 1-byte opcode ($CD)
		// with no prefix; the rest use the $10 prefix. STQ has
		// no immediate form.
		// imm=5/5, dir=8/7, ext=9/8
		case 0x00cd:		// LDQ imm
			target_emul = 5;
			target_native = 5;
			break;
		case 0x10dc:		// LDQ dir
		case 0x10dd:		// STQ dir
			target_emul = 8;
			target_native = 7;
			break;
		case 0x10fc:		// LDQ ext
		case 0x10fd:		// STQ ext
			target_emul = 9;
			target_native = 8;
			break;

		// ADDE / SUBE / CMPE (8-bit on E): same pattern as LDE
		case 0x118b:		// ADDE imm
		case 0x1180:		// SUBE imm
		case 0x1181:		// CMPE imm
			target_emul = 3;
			target_native = 3;
			break;
		case 0x119b:		// ADDE dir
		case 0x1190:		// SUBE dir
		case 0x1191:		// CMPE dir
			target_emul = 5;
			target_native = 4;
			break;
		case 0x11bb:		// ADDE ext
		case 0x11b0:		// SUBE ext
		case 0x11b1:		// CMPE ext
			target_emul = 6;
			target_native = 5;
			break;

		// ADDF / SUBF / CMPF (8-bit on F): same pattern
		case 0x11cb:		// ADDF imm
		case 0x11c0:		// SUBF imm
		case 0x11c1:		// CMPF imm
			target_emul = 3;
			target_native = 3;
			break;
		case 0x11db:		// ADDF dir
		case 0x11d0:		// SUBF dir
		case 0x11d1:		// CMPF dir
			target_emul = 5;
			target_native = 4;
			break;
		case 0x11fb:		// ADDF ext
		case 0x11f0:		// SUBF ext
		case 0x11f1:		// CMPF ext
			target_emul = 6;
			target_native = 5;
			break;

		// ADDW / SUBW / CMPW (16-bit on W):
		// imm=5/4, dir=7/5, ext=8/6
		case 0x108b:		// ADDW imm
		case 0x1080:		// SUBW imm
		case 0x1081:		// CMPW imm
			target_emul = 5;
			target_native = 4;
			break;
		case 0x109b:		// ADDW dir
		case 0x1090:		// SUBW dir
		case 0x1091:		// CMPW dir
			target_emul = 7;
			target_native = 5;
			break;
		case 0x10bb:		// ADDW ext
		case 0x10b0:		// SUBW ext
		case 0x10b1:		// CMPW ext
			target_emul = 8;
			target_native = 6;
			break;

		// Single-byte unary ops on D / W (3/2):
		// $1040 NEGD, $1043 COMD, $1044 LSRD, $1046 RORD,
		// $1047 ASRD, $1048 ASLD, $1049 ROLD, $104A DECD,
		// $104C INCD, $104D TSTD, $104F CLRD
		case 0x1040: case 0x1043: case 0x1044: case 0x1046:
		case 0x1047: case 0x1048: case 0x1049: case 0x104a:
		case 0x104c: case 0x104d: case 0x104f:
		// $1053 COMW, $1054 LSRW, $1056 RORW, $1057 ASRW,
		// $1058 ASLW, $1059 ROLW, $105A DECW, $105C INCW,
		// $105D TSTW, $105F CLRW (no NEGW)
		case 0x1053: case 0x1054: case 0x1056: case 0x1057:
		case 0x1058: case 0x1059: case 0x105a: case 0x105c:
		case 0x105d: case 0x105f:
		// $1143 COME, $114A DECE, $114C INCE, $114D TSTE,
		// $114F CLRE
		case 0x1143: case 0x114a: case 0x114c: case 0x114d:
		case 0x114f:
		// $1153 COMF, $115A DECF, $115C INCF, $115D TSTF,
		// $115F CLRF
		case 0x1153: case 0x115a: case 0x115c: case 0x115d:
		case 0x115f:
			target_emul = 3;
			target_native = 2;
			break;

		default:
			return;
	}

	int target = md.nm ? target_native : target_emul;
	int actual = (int)(cycles - cycles_before);
	cycles += (target - actual);
}

//----------------------------------------------------------------------------
// Load/store on the 6309 accumulators (E, F, W, Q).
//----------------------------------------------------------------------------

void hd6309::lde()
{
	insn = "LDE";
	help_ld(e);
}

void hd6309::ldf()
{
	insn = "LDF";
	help_ld(f);
}

void hd6309::ldw()
{
	insn = "LDW";
	help_ld(w);
}

void hd6309::ldq()
{
	insn = "LDQ";
	DWord val;
	if (mode == immediate) {
		val = fetch_dword();
		operand32 = val;	// retained for disasm
	} else {
		val = read_dword(fetch_effective_address());
	}
	setq(val);
	cc.n = (val & 0x80000000u) != 0;
	cc.z = (val == 0);
	cc.v = 0;
}

void hd6309::ste()
{
	insn = "STE";
	help_st(e);
}

void hd6309::stf()
{
	insn = "STF";
	help_st(f);
}

void hd6309::stw()
{
	insn = "STW";
	help_st(w);
}

void hd6309::stq()
{
	insn = "STQ";
	DWord val = getq();
	write_dword(fetch_effective_address(), val);
	cc.n = (val & 0x80000000u) != 0;
	cc.z = (val == 0);
	cc.v = 0;
}

//----------------------------------------------------------------------------
// ADD/SUB/CMP on the 6309 accumulators (E, F, W).
//----------------------------------------------------------------------------

void hd6309::adde()
{
	insn = "ADDE";
	help_add(e);
}

void hd6309::addf()
{
	insn = "ADDF";
	help_add(f);
}

void hd6309::addw()
{
	insn = "ADDW";
	help_add(w);
}

void hd6309::sube()
{
	insn = "SUBE";
	help_sub(e);
}

void hd6309::subf()
{
	insn = "SUBF";
	help_sub(f);
}

void hd6309::subw()
{
	insn = "SUBW";
	help_sub(w);
}

void hd6309::cmpe()
{
	insn = "CMPE";
	help_cmp(e);
}

void hd6309::cmpf()
{
	insn = "CMPF";
	help_cmp(f);
}

void hd6309::cmpw()
{
	insn = "CMPW";
	help_cmp(w);
}

//----------------------------------------------------------------------------
// Inter-register (R-form) ALU helpers. The flag logic mirrors the
// memory-form helpers in mc6809in.cpp but takes the second operand
// directly so the operation can be applied between two registers.
// 8-bit ADC/SBC/AND/OR/EOR forms exist on the 6809 already; the
// 16-bit forms of those are 6309-only and live only here.
//----------------------------------------------------------------------------

void hd6309::help_addr(Byte src, Byte& dst)
{
	{
		Byte t = (dst & 0x0f) + (src & 0x0f);
		cc.h = btst(t, 4);
	}
	{
		Byte t = (dst & 0x7f) + (src & 0x7f);
		cc.v = btst(t, 7);
	}
	{
		Word t = (Word)dst + src;
		cc.c = btst(t, 8);
		dst = (Byte)(t & 0xff);
	}
	cc.v ^= cc.c;
	cc.n = btst(dst, 7);
	cc.z = !dst;
}

void hd6309::help_addr(Word src, Word& dst)
{
	{
		Word t = (dst & 0x7fff) + (src & 0x7fff);
		cc.v = btst(t, 15);
	}
	{
		DWord t = (DWord)dst + src;
		cc.c = btst(t, 16);
		dst = (Word)(t & 0xffff);
	}
	cc.v ^= cc.c;
	cc.n = btst(dst, 15);
	cc.z = !dst;
}

void hd6309::help_adcr(Byte src, Byte& dst)
{
	{
		Byte t = (dst & 0x0f) + (src & 0x0f) + cc.c;
		cc.h = btst(t, 4);
	}
	{
		Byte t = (dst & 0x7f) + (src & 0x7f) + cc.c;
		cc.v = btst(t, 7);
	}
	{
		Word t = (Word)dst + src + cc.c;
		cc.c = btst(t, 8);
		dst = (Byte)(t & 0xff);
	}
	cc.v ^= cc.c;
	cc.n = btst(dst, 7);
	cc.z = !dst;
}

void hd6309::help_adcr(Word src, Word& dst)
{
	{
		Word t = (dst & 0x7fff) + (src & 0x7fff) + cc.c;
		cc.v = btst(t, 15);
	}
	{
		DWord t = (DWord)dst + src + cc.c;
		cc.c = btst(t, 16);
		dst = (Word)(t & 0xffff);
	}
	cc.v ^= cc.c;
	cc.n = btst(dst, 15);
	cc.z = !dst;
}

void hd6309::help_subr(Byte src, Byte& dst)
{
	int t = dst - src;
	cc.v = btst((Byte)(dst ^ src ^ t ^ (t >> 1)), 7);
	cc.c = btst((Word)t, 8);
	cc.n = btst((Byte)t, 7);
	dst = (Byte)(t & 0xff);
	cc.z = !dst;
}

void hd6309::help_subr(Word src, Word& dst)
{
	int t = dst - src;
	cc.v = btst((DWord)(dst ^ src ^ t ^ (t >> 1)), 15);
	cc.c = btst((DWord)t, 16);
	cc.n = btst((DWord)t, 15);
	dst = (Word)(t & 0xffff);
	cc.z = !dst;
}

void hd6309::help_sbcr(Byte src, Byte& dst)
{
	int t = dst - src - cc.c;
	cc.v = btst((Byte)(dst ^ src ^ t ^ (t >> 1)), 7);
	cc.c = btst((Word)t, 8);
	cc.n = btst((Byte)t, 7);
	dst = (Byte)(t & 0xff);
	cc.z = !dst;
}

void hd6309::help_sbcr(Word src, Word& dst)
{
	int t = dst - src - cc.c;
	cc.v = btst((DWord)(dst ^ src ^ t ^ (t >> 1)), 15);
	cc.c = btst((DWord)t, 16);
	cc.n = btst((DWord)t, 15);
	dst = (Word)(t & 0xffff);
	cc.z = !dst;
}

void hd6309::help_andr(Byte src, Byte& dst)
{
	dst = dst & src;
	cc.v = 0;
	cc.n = btst(dst, 7);
	cc.z = !dst;
}

void hd6309::help_andr(Word src, Word& dst)
{
	dst = dst & src;
	cc.v = 0;
	cc.n = btst(dst, 15);
	cc.z = !dst;
}

void hd6309::help_orr(Byte src, Byte& dst)
{
	dst = dst | src;
	cc.v = 0;
	cc.n = btst(dst, 7);
	cc.z = !dst;
}

void hd6309::help_orr(Word src, Word& dst)
{
	dst = dst | src;
	cc.v = 0;
	cc.n = btst(dst, 15);
	cc.z = !dst;
}

void hd6309::help_eorr(Byte src, Byte& dst)
{
	dst = dst ^ src;
	cc.v = 0;
	cc.n = btst(dst, 7);
	cc.z = !dst;
}

void hd6309::help_eorr(Word src, Word& dst)
{
	dst = dst ^ src;
	cc.v = 0;
	cc.n = btst(dst, 15);
	cc.z = !dst;
}

void hd6309::help_cmpr(Byte src, Byte dst)
{
	int t = dst - src;
	cc.v = btst((Byte)(dst ^ src ^ t ^ (t >> 1)), 7);
	cc.c = btst((Word)t, 8);
	cc.n = btst((Byte)t, 7);
	cc.z = !(t & 0xff);
}

void hd6309::help_cmpr(Word src, Word dst)
{
	int t = dst - src;
	cc.v = btst((DWord)(dst ^ src ^ t ^ (t >> 1)), 15);
	cc.c = btst((DWord)t, 16);
	cc.n = btst((DWord)t, 15);
	cc.z = !(t & 0xffff);
}

// Auto-promotion for mismatched-size R-form operands (Atkinson:
// "default to using the identical sized register"). A and B map to D,
// E and F map to W. CC and DP have no 16-bit pair on the 6309 and
// produce undefined results per the documentation; we zero-extend so
// the behavior is at least deterministic. The "0" register reads as
// zero and writes are discarded.
Word hd6309::rform_promote_read(int code)
{
	if (is_word_code(code)) {
		return wordrefreg(code);
	}
	switch (code) {
		case  8: case  9: return d;
		case 14: case 15: return w;
		case 12: case 13: return 0;
	}
	return (Word)byterefreg(code);
}

void hd6309::rform_promote_write(int code, Word value)
{
	if (is_word_code(code)) {
		wordrefreg(code) = value;
		return;
	}
	switch (code) {
		case  8: case  9: d = value; return;
		case 14: case 15: w = value; return;
		case 12: case 13: return;
	}
	byterefreg(code) = (Byte)(value & 0xff);
}

//----------------------------------------------------------------------------
// R-form instruction methods. Each parses the postbyte, classifies
// each operand register by size, and dispatches to the matching
// helper overload. Mismatched-size pairs auto-promote 8-bit operands
// to their 16-bit pair and run the word-width helper; CMPR omits the
// final writeback.
//
// The base decoder classifies $1030-$1037 as inherent mode (the same
// nibble pattern PSHSW etc. use), so fetch_operand() would route via
// fetch_effective_address() and trap. We pull the postbyte directly
// and stash it in `post` so disasm can render it like TFR/EXG.
//----------------------------------------------------------------------------

void hd6309::addr()
{
	insn = "ADDR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_addr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_addr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_addr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::adcr()
{
	insn = "ADCR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_adcr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_adcr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_adcr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::subr()
{
	insn = "SUBR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_subr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_subr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_subr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::sbcr()
{
	insn = "SBCR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_sbcr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_sbcr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_sbcr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::andr()
{
	insn = "ANDR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_andr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_andr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_andr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::orr()
{
	insn = "ORR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_orr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_orr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_orr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::eorr()
{
	insn = "EORR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_eorr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_eorr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_eorr(src, dst);
		rform_promote_write(r1, dst);
	}
	cycles += 4;
}

void hd6309::cmpr()
{
	insn = "CMPR";
	post = fetch();
	int r0 = (post & 0xf0) >> 4;
	int r1 = post & 0x0f;
	bool w0 = is_word_code(r0);
	bool w1 = is_word_code(r1);
	if (w0 && w1) {
		help_cmpr(wordrefreg(r0), wordrefreg(r1));
	} else if (!w0 && !w1) {
		help_cmpr(byterefreg(r0), byterefreg(r1));
	} else {
		Word src = rform_promote_read(r0);
		Word dst = rform_promote_read(r1);
		help_cmpr(src, dst);
	}
	cycles += 4;
}

//----------------------------------------------------------------------------
// 16-bit forms of the unary CC-setting helpers. The 6809 has byte-only
// versions in mc6809; the 6309 needs word versions for the new D/W ops.
//----------------------------------------------------------------------------

void hd6309::help_clr(Word& x)
{
	cc.value &= 0xf0;
	cc.value |= 0x04;
	x = 0;
	++cycles;
}

void hd6309::help_com(Word& x)
{
	x = ~x;
	cc.c = 1;
	cc.v = 0;
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

void hd6309::help_dec(Word& x)
{
	cc.v = (x == 0x8000);
	x = x - 1;
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

void hd6309::help_inc(Word& x)
{
	cc.v = (x == 0x7fff);
	x = x + 1;
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

void hd6309::help_neg(Word& x)
{
	int	t = 0 - x;

	cc.v = btst((DWord)(x ^ t ^ (t >> 1)), 15);
	cc.c = btst((DWord)t, 16);
	cc.n = btst((DWord)t, 15);
	x = (Word)(t & 0xffff);
	cc.z = !x;
	++cycles;
}

void hd6309::help_tst(Word x)
{
	cc.v = 0;
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

//----------------------------------------------------------------------------
// INC/DEC/NEG/COM/TST/CLR on the 6309 accumulators.
//----------------------------------------------------------------------------

void hd6309::incd()
{
	insn = "INCD";
	help_inc(d);
}

void hd6309::ince()
{
	insn = "INCE";
	help_inc(e);
}

void hd6309::incf()
{
	insn = "INCF";
	help_inc(f);
}

void hd6309::incw()
{
	insn = "INCW";
	help_inc(w);
}

void hd6309::decd()
{
	insn = "DECD";
	help_dec(d);
}

void hd6309::dece()
{
	insn = "DECE";
	help_dec(e);
}

void hd6309::decf()
{
	insn = "DECF";
	help_dec(f);
}

void hd6309::decw()
{
	insn = "DECW";
	help_dec(w);
}

void hd6309::negd()
{
	insn = "NEGD";
	help_neg(d);
}

void hd6309::comd()
{
	insn = "COMD";
	help_com(d);
}

void hd6309::come()
{
	insn = "COME";
	help_com(e);
}

void hd6309::comf()
{
	insn = "COMF";
	help_com(f);
}

void hd6309::comw()
{
	insn = "COMW";
	help_com(w);
}

void hd6309::tstd()
{
	insn = "TSTD";
	help_tst(d);
}

void hd6309::tste()
{
	insn = "TSTE";
	help_tst(e);
}

void hd6309::tstf()
{
	insn = "TSTF";
	help_tst(f);
}

void hd6309::tstw()
{
	insn = "TSTW";
	help_tst(w);
}

void hd6309::clrd()
{
	insn = "CLRD";
	help_clr(d);
}

void hd6309::clre()
{
	insn = "CLRE";
	help_clr(e);
}

void hd6309::clrf()
{
	insn = "CLRF";
	help_clr(f);
}

void hd6309::clrw()
{
	insn = "CLRW";
	help_clr(w);
}

//----------------------------------------------------------------------------
// 16-bit forms of the shift/rotate helpers (6309-only).
//----------------------------------------------------------------------------

void hd6309::help_asr(Word& x)
{
	cc.c = btst(x, 0);
	x >>= 1;
	if ((cc.n = btst(x, 14)) != 0) {
		bset(x, 15);
	}
	cc.z = !x;
	++cycles;
}

void hd6309::help_lsl(Word& x)
{
	cc.c = btst(x, 15);
	cc.v = btst(x, 15) ^ btst(x, 14);
	x <<= 1;
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

void hd6309::help_lsr(Word& x)
{
	cc.c = btst(x, 0);
	x >>= 1;
	cc.n = 0;
	cc.z = !x;
	++cycles;
}

void hd6309::help_rol(Word& x)
{
	int oc = cc.c;
	cc.v = btst(x, 15) ^ btst(x, 14);
	cc.c = btst(x, 15);
	x = x << 1;
	if (oc) {
		bset(x, 0);
	}
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

void hd6309::help_ror(Word& x)
{
	int oc = cc.c;
	cc.c = btst(x, 0);
	x = x >> 1;
	if (oc) {
		bset(x, 15);
	}
	cc.n = btst(x, 15);
	cc.z = !x;
	++cycles;
}

//----------------------------------------------------------------------------
// Shift/rotate on D and W. ASL/LSL share opcodes so each has just one
// implementation; alias mnemonics can be picked up by the assembler.
//----------------------------------------------------------------------------

void hd6309::asld()
{
	insn = "ASLD";
	help_lsl(d);
}

void hd6309::asrd()
{
	insn = "ASRD";
	help_asr(d);
}

void hd6309::lsrd()
{
	insn = "LSRD";
	help_lsr(d);
}

void hd6309::rold()
{
	insn = "ROLD";
	help_rol(d);
}

void hd6309::rord()
{
	insn = "RORD";
	help_ror(d);
}

void hd6309::aslw()
{
	insn = "ASLW";
	help_lsl(w);
}

void hd6309::asrw()
{
	insn = "ASRW";
	help_asr(w);
}

void hd6309::lsrw()
{
	insn = "LSRW";
	help_lsr(w);
}

void hd6309::rolw()
{
	insn = "ROLW";
	help_rol(w);
}

void hd6309::rorw()
{
	insn = "RORW";
	help_ror(w);
}

//----------------------------------------------------------------------------
// Sign-extend W into Q: D becomes 0x0000 or 0xFFFF mirroring W's sign bit.
// W is left unchanged. Z and N reflect the resulting Q value (since the
// high word of Q is fully determined by W's MSB, Z = (W == 0) and N = W[15]).
//----------------------------------------------------------------------------

void hd6309::sexw()
{
	insn = "SEXW";
	d = btst(w, 15) ? 0xffff : 0x0000;
	cc.n = btst(w, 15);
	cc.z = !w;
	cycles += 4;
}

//----------------------------------------------------------------------------
// Push/pull the W register on either stack. No postbyte: the register set
// is fixed (just W), so these are simpler than the 6809 PSHS/PSHU.
//----------------------------------------------------------------------------

void hd6309::pshsw()
{
	insn = "PSHSW";
	do_psh(s, w);
	cycles += 2;
}

void hd6309::pulsw()
{
	insn = "PULSW";
	do_pul(s, w);
	cycles += 2;
}

void hd6309::pshuw()
{
	insn = "PSHUW";
	do_psh(u, w);
	cycles += 2;
}

void hd6309::puluw()
{
	insn = "PULUW";
	do_pul(u, w);
	cycles += 2;
}

//----------------------------------------------------------------------------
// In-memory bit logic: AIM, OIM, EIM, TIM.
//
// Encoding: opcode, mask byte, then a standard direct / indexed / extended
// address. The mask is fetched first; fetch_effective_address resolves the
// memory operand afterwards. AIM/OIM/EIM read-modify-write the location;
// TIM only sets flags from (mem & mask) without writing back. All four
// clear V and update N and Z from the masked result.
//----------------------------------------------------------------------------

void hd6309::aim()
{
	insn = "AIM";
	mask_byte = fetch();
	Word addr = fetch_effective_address();
	Byte val = read(addr) & mask_byte;
	cc.n = btst(val, 7);
	cc.z = !val;
	cc.v = 0;
	write(addr, val);
}

void hd6309::oim()
{
	insn = "OIM";
	mask_byte = fetch();
	Word addr = fetch_effective_address();
	Byte val = read(addr) | mask_byte;
	cc.n = btst(val, 7);
	cc.z = !val;
	cc.v = 0;
	write(addr, val);
}

void hd6309::eim()
{
	insn = "EIM";
	mask_byte = fetch();
	Word addr = fetch_effective_address();
	Byte val = read(addr) ^ mask_byte;
	cc.n = btst(val, 7);
	cc.z = !val;
	cc.v = 0;
	write(addr, val);
}

void hd6309::tim()
{
	insn = "TIM";
	mask_byte = fetch();
	Word addr = fetch_effective_address();
	Byte val = read(addr) & mask_byte;
	cc.n = btst(val, 7);
	cc.z = !val;
	cc.v = 0;
}

//----------------------------------------------------------------------------
// Signed multiply and divide.
//
// MULD: 16-bit signed D * M -> 32-bit signed result in Q (D high, W low).
// DIVD: 16-bit signed D / 8-bit signed M -> 8-bit quotient in B, remainder
//       in A. V is set on /0 or quotient overflow; registers are untouched
//       in those cases.
// DIVQ: 32-bit signed Q / 16-bit signed M -> 16-bit quotient in W, remainder
//       in D. Same overflow / divide-by-zero handling.
//
// Divide-by-zero also sets MD.dz; the actual trap dispatch is wired up in
// the illegal-opcode-trap phase.
//----------------------------------------------------------------------------

void hd6309::muld()
{
	insn = "MULD";
	int16_t multiplier = (int16_t)fetch_word_operand();
	int32_t result = (int32_t)(int16_t)d * multiplier;
	setq((DWord)(uint32_t)result);
	cc.n = (result < 0);
	cc.z = (result == 0);
	cycles += 10;
}

void hd6309::divd()
{
	insn = "DIVD";
	int8_t divisor = (int8_t)fetch_operand();
	if (divisor == 0) {
		md.dz = 1;
		cc.v = 1;
		take_trap();
		return;
	}
	int16_t dividend = (int16_t)d;
	int32_t quotient = dividend / divisor;
	if (quotient > 127 || quotient < -128) {
		// Range overflow: per datasheet, leave registers unchanged
		// and signal via V.
		cc.v = 1;
	} else {
		int8_t q = (int8_t)quotient;
		int8_t r = (int8_t)(dividend % divisor);
		b = (Byte)q;
		a = (Byte)r;
		cc.n = (q < 0);
		cc.z = (q == 0);
		cc.c = btst((Byte)q, 0);
		cc.v = 0;
	}
	cycles += 24;
}

void hd6309::divq()
{
	insn = "DIVQ";
	int16_t divisor = (int16_t)fetch_word_operand();
	if (divisor == 0) {
		md.dz = 1;
		cc.v = 1;
		take_trap();
		return;
	}
	int32_t dividend = (int32_t)getq();
	int64_t quotient = (int64_t)dividend / divisor;
	if (quotient > 32767 || quotient < -32768) {
		cc.v = 1;
	} else {
		int16_t q = (int16_t)quotient;
		int16_t r = (int16_t)(dividend % divisor);
		w = (Word)q;
		d = (Word)r;
		cc.n = (q < 0);
		cc.z = (q == 0);
		cc.c = btst((Word)q, 0);
		cc.v = 0;
	}
	cycles += 32;
}

//----------------------------------------------------------------------------
// Block transfer: TFM r+,r+ / r-,r- / r+,r / r,r+.
//
// W is the byte count; src and dst are encoded by the postbyte using the
// standard 16-bit register codes (0..7). The instruction is interruptible:
// we transfer one byte per dispatch and back PC up to the TFM opcode while
// W != 0, so any interrupt naturally lands between bytes and RTI resumes
// the loop. When W reaches 0 we leave PC pointing at the next instruction
// and the loop exits.
//----------------------------------------------------------------------------

void hd6309::tfm()
{
	insn = "TFM";
	// fetch() directly: mc6809::fetch_instruction sets mode=inherent for
	// $113x, so fetch_operand would route through fetch_effective_address
	// and trap. We also store the postbyte in the inherited `post` member
	// so disasm_operand can render the source/destination registers.
	post = fetch();
	int r1_code = (post & 0xf0) >> 4;
	int r2_code = (post & 0x0f);

	// TFM operands must be 16-bit registers (codes 0..7).
	if (r1_code > 7 || r2_code > 7) {
		invalid("invalid TFM operand");
		return;
	}

	Word& src = wordrefreg(r1_code);
	Word& dst = wordrefreg(r2_code);

	if (w == 0) {
		// Empty transfer: nothing to do but consume cycles.
		cycles += 6;
		return;
	}

	// Transfer one byte
	write(dst, read(src));

	// Adjust src/dst per variant.
	switch (ir) {
		case 0x1138:	// r+, r+
			++src; ++dst;
			break;
		case 0x1139:	// r-, r-
			--src; --dst;
			break;
		case 0x113a:	// r+, r (dst constant)
			++src;
			break;
		case 0x113b:	// r, r+ (src constant)
			++dst;
			break;
	}

	--w;

	if (w != 0) {
		// More bytes pending: rewind PC to re-fetch the TFM opcode
		// and postbyte on the next tick. The instruction is 3 bytes
		// (prefix $11, opcode, postbyte).
		pc -= 3;
	}
	cycles += 3;
}

//----------------------------------------------------------------------------
// CC/memory single-bit transfer family.
//
// Postbyte layout:
//   bits 7..6: register selector (00 = CC, 01 = A, 10 = B; 11 = invalid)
//   bits 5..3: register bit index (0..7)
//   bits 2..0: memory bit index  (0..7)
// The address byte that follows is direct mode (combined with DP).
//
// All eight ops share the same postbyte parse and the same read-of-memory;
// only the per-bit operation and write-back target differ.
//----------------------------------------------------------------------------

void hd6309::bit_transfer()
{
	post = fetch();				// store in inherited member for disasm
	int r_sel = (post >> 6) & 3;
	int r_bit = (post >> 3) & 7;
	int m_bit = post & 7;

	if (r_sel == 3) {
		invalid("invalid bit-transfer register");
		return;
	}

	Byte addr_low = fetch();
	operand = addr_low;			// retain for disasm
	Word addr = ((Word)dp << 8) | addr_low;

	Byte& reg = (r_sel == 0) ? cc.value
		  : (r_sel == 1) ? a
		  :                b;	// r_sel == 2

	Byte mem = read(addr);
	bool r_b = btst(reg, r_bit);
	bool m_b = btst(mem, m_bit);
	bool result = false;

	switch (ir) {
	case 0x1130:
		insn = "BAND";
		result = r_b && m_b;
		break;
	case 0x1131:
		insn = "BIAND";
		result = r_b && !m_b;
		break;
	case 0x1132:
		insn = "BOR";
		result = r_b || m_b;
		break;
	case 0x1133:
		insn = "BIOR";
		result = r_b || !m_b;
		break;
	case 0x1134:
		insn = "BEOR";
		result = r_b != m_b;
		break;
	case 0x1135:
		insn = "BIEOR";
		result = r_b == m_b;
		break;
	case 0x1136:
		insn = "LDBT";
		result = m_b;
		break;
	case 0x1137:
		insn = "STBT";
		if (r_b) {
			bset(mem, m_bit);
		} else {
			bclr(mem, m_bit);
		}
		write(addr, mem);
		cycles += 7;
		return;
	}

	if (result) {
		bset(reg, r_bit);
	} else {
		bclr(reg, r_bit);
	}
	cycles += 7;
}

//----------------------------------------------------------------------------
// Native-mode interrupt stack frames.
//
// In emulation mode the entire frame is identical to the MC6809:
//     low addr  -> CC, A, B, DP, X, Y, U, PC <- high addr
// In native mode (MD.nm = 1) the frame additionally carries E and F:
//     low addr  -> CC, A, B, E, F, DP, X, Y, U, PC <- high addr
//
// FIRQ uses the entire frame when MD.fm = 1 (FIRQ "full stack") and the
// short two-byte frame (CC, PC) otherwise, matching MC6809.
//----------------------------------------------------------------------------

void hd6309::push_entire(Word& sp)
{
	do_psh(sp, pc);
	do_psh(sp, u);
	do_psh(sp, y);
	do_psh(sp, x);
	do_psh(sp, dp);
	if (md.nm) {
		do_psh(sp, f);
		do_psh(sp, e);
	}
	do_psh(sp, b);
	do_psh(sp, a);
	do_psh(sp, cc.value);
}

void hd6309::pull_entire(Word& sp)
{
	do_pul(sp, cc.value);
	do_pul(sp, a);
	do_pul(sp, b);
	if (md.nm) {
		do_pul(sp, e);
		do_pul(sp, f);
	}
	do_pul(sp, dp);
	do_pul(sp, x);
	do_pul(sp, y);
	do_pul(sp, u);
	do_pul(sp, pc);
}

void hd6309::do_nmi()
{
	if (!waiting_cwai) {
		cc.e = 1;
		push_entire(s);
	}
	cc.f = cc.i = 1;
	pc = read_word(vector_nmi);
}

void hd6309::do_irq()
{
	if (!waiting_cwai) {
		cc.e = 1;
		push_entire(s);
	}
	cc.f = cc.i = 1;
	pc = read_word(vector_irq);
}

void hd6309::do_firq()
{
	if (!waiting_cwai) {
		if (md.fm) {
			cc.e = 1;
			push_entire(s);
		} else {
			cc.e = 0;
			help_psh(0x81, s, u);
		}
	}
	cc.f = cc.i = 1;
	pc = read_word(vector_firq);
}

void hd6309::swi()
{
	insn = "SWI";
	cc.e = 1;
	push_entire(s);
	cc.f = cc.i = 1;
	pc = read_word(vector_swi);
	cycles += 4;
}

void hd6309::swi2()
{
	insn = "SWI2";
	cc.e = 1;
	push_entire(s);
	pc = read_word(vector_swi2);
	cycles += 4;
}

void hd6309::swi3()
{
	insn = "SWI3";
	cc.e = 1;
	push_entire(s);
	pc = read_word(vector_swi3);
	cycles += 4;
}

void hd6309::cwai()
{
	insn = "CWAI";
	Byte mask = fetch_operand();
	cc.value &= mask;
	cc.e = 1;
	push_entire(s);
	cycles += 2;
	waiting_cwai = true;
}

void hd6309::rti()
{
	insn = "RTI";
	// Peek at CC.e first to decide which frame to pull. The byte at
	// (s) is CC, since CC is pushed last and ends up at the lowest
	// address.
	mc6809_cc peek;
	peek.value = read(s);
	if (peek.e) {
		pull_entire(s);
	} else {
		// Short frame: CC, PC only.
		do_pul(s, cc.value);
		do_pul(s, pc);
	}
	cycles += 2;
}

//----------------------------------------------------------------------------
// MD register access.
//
// LDMD #imm  : writes the user-settable bits (NM and FM) of MD from the
//              immediate and clears the trap-status bits IL and DZ.
// BITMD #imm : tests bits in MD against the immediate. Z reflects the
//              AND; the IL and DZ bits actually tested are cleared after
//              being read (the standard mechanism for acknowledging a
//              pending trap).
//----------------------------------------------------------------------------

void hd6309::ldmd()
{
	insn = "LDMD";
	Byte v = fetch();		// immediate operand
	operand = v;			// retain for disasm
	md.nm = btst(v, 0);
	md.fm = btst(v, 1);
	md.il = 0;
	md.dz = 0;
	cycles += 5;
}

void hd6309::bitmd()
{
	insn = "BITMD";
	Byte v = fetch();		// immediate operand
	operand = v;			// retain for disasm
	Byte t = md.value & v;
	cc.z = (t == 0);
	// Clear the trap-status bits that were just tested.
	if (btst(v, 6)) {
		md.il = 0;
	}
	if (btst(v, 7)) {
		md.dz = 0;
	}
	cycles += 4;
}

//----------------------------------------------------------------------------
// Illegal-instruction and divide-by-zero traps.
//
// Both traps share the same dispatch: push the entire state (the trap is
// always "entire") and vector through $FFF0 with I and F set. The cause
// can be identified by the trap handler reading MD (IL=1 -> illegal,
// DZ=1 -> divide-by-zero). PC at trap entry points just past the offending
// instruction, so RTI returns to whatever follows.
//----------------------------------------------------------------------------

void hd6309::take_trap()
{
	cc.e = 1;
	push_entire(s);
	cc.f = cc.i = 1;
	pc = read_word(vector_reserved);
	cycles += 20;
}

void hd6309::invalid(const char* msg)
{
	(void)msg;
	md.il = 1;
	take_trap();
}

//----------------------------------------------------------------------------
// Disassembly operand rendering for the 6309-specific instructions.
//
// Falls through to mc6809::disasm_operand for any opcode we don't need to
// reformat. The base routine already covers EXG/TFR (with the new register
// codes picked up by the extended regnames table) and every standard
// addressing mode used by the 6309 load/store/ALU additions.
//----------------------------------------------------------------------------

namespace {

	template<typename ... Args>
	std::string disasm_fmt(const std::string& format, Args ... args)
	{
		int size = ::snprintf(nullptr, 0, format.c_str(), args ...) + 1;
		if (size <= 0) {
			return "string formatting error";
		}
		std::unique_ptr<char[]> buf(new char[size]);
		::snprintf(buf.get(), size, format.c_str(), args ...);
		return std::string(buf.get(), buf.get() + size - 1);
	}

}  // namespace

std::string hd6309::disasm_operand()
{
	static const char* tfm_regs[] = {
		"D", "X", "Y", "U", "S", "PC", "W", "V"
	};
	static const char* bit_regs[] = {
		"CC", "A", "B", "?"
	};

	switch (ir) {
	// TFM r+,r+ / r-,r- / r+,r / r,r+
	case 0x1138: case 0x1139: case 0x113a: case 0x113b: {
		int rs = (post >> 4) & 0x0f;
		int rd = post & 0x0f;
		const char* sname = (rs < 8) ? tfm_regs[rs] : "?";
		const char* dname = (rd < 8) ? tfm_regs[rd] : "?";
		const char* s_suffix = "";
		const char* d_suffix = "";
		switch (ir) {
		case 0x1138: s_suffix = "+"; d_suffix = "+"; break;
		case 0x1139: s_suffix = "-"; d_suffix = "-"; break;
		case 0x113a: s_suffix = "+";                 break;
		case 0x113b:                 d_suffix = "+"; break;
		}
		return disasm_fmt("%s%s,%s%s",
			sname, s_suffix, dname, d_suffix);
	}

	// BAND / BIAND / BOR / BIOR / BEOR / BIEOR / LDBT / STBT
	case 0x1130: case 0x1131: case 0x1132: case 0x1133:
	case 0x1134: case 0x1135: case 0x1136: case 0x1137: {
		int r_sel = (post >> 6) & 3;
		int r_bit = (post >> 3) & 7;
		int m_bit = post & 7;
		return disasm_fmt("%s.%d,<$%02X.%d",
			bit_regs[r_sel], r_bit, operand & 0xff, m_bit);
	}

	// AIM / OIM / EIM / TIM: show "#$mask,<addr>" with the address
	// rendered in the inherited style for direct / indexed / extended.
	case 0x0001: case 0x0061: case 0x0071:	// OIM
	case 0x0002: case 0x0062: case 0x0072:	// AIM
	case 0x0005: case 0x0065: case 0x0075:	// EIM
	case 0x000b: case 0x006b: case 0x007b:	// TIM
		return disasm_fmt("#$%02X,%s",
			mask_byte, mc6809::disasm_operand().c_str());

	// LDMD / BITMD: immediate stored in operand; mc6809 thinks the mode
	// is inherent for these, so render directly here.
	case 0x113c: case 0x113d:
		return disasm_fmt("#$%02X", operand & 0xff);

	// LDQ #imm: 32-bit immediate retained in operand32.
	case 0x00cd:
		return disasm_fmt("#$%08X", operand32);

	// Inter-register ALU ops: postbyte names two registers, same
	// encoding as TFR/EXG.
	case 0x1030: case 0x1031: case 0x1032: case 0x1033:
	case 0x1034: case 0x1035: case 0x1036: case 0x1037: {
		static const char* regnames[] = {
			"D",  "X",  "Y",  "U",  "S",  "PC", "W", "V",
			"A",  "B",  "CC", "DP", "0",  "0",  "E", "F",
		};
		int r0 = (post >> 4) & 0x0f;
		int r1 = post & 0x0f;
		return disasm_fmt("%s,%s", regnames[r0], regnames[r1]);
	}
	}

	return mc6809::disasm_operand();
}
