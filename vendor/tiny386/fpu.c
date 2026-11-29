// incomplete x87 emulation, use at your own risk!
// no exception delivery, limited float80 arithmetic
#if defined(USE_AMD64)
#include "amd64.h"
#else
#include "i386.h"
#endif
#include "fpu.h"
#include <string.h>
#include <stdlib.h>
#include <assert.h>

typedef struct {
	uint32_t mant0;
	uint32_t mant1;
	uint16_t high;
} F80;

union union64 {
	double f;
	uint64_t i;
};

union union32 {
	float f;
	uint32_t i;
};

#ifndef USE_FLOAT80
#include <math.h>
#define BIAS80 16383
#define BIAS64 1023
static F80 tof80(double val)
{
	union union64 u = { .f = val };
	uint64_t v = u.i;
	int sign = v >> 63;
	int exp = (v >> 52) & ((1 << 11) - 1);
	uint64_t mant80 = (v & (((uint64_t) 1 << 52) - 1)) << 11;
	if (exp == 0) {
		// zero or subnormal
		if (mant80 != 0) {
			// subnormal
			/* Move the highest set significand bit to the explicit integer bit. */
			int shift = __builtin_clzll(mant80);
			mant80 <<= shift;
			exp += BIAS80 - BIAS64 + 1 - shift;
		}
	} else if (exp == (1 << 11) - 1) {
		// inf or nan
		mant80 |= (uint64_t) 1 << 63;
		exp = 0x7fff;
	} else {
		// normal
		mant80 |= (uint64_t) 1 << 63;
		exp += BIAS80 - BIAS64;
	}

	F80 res;
	res.high = (sign << 15) | (uint16_t) exp;
	res.mant1 = mant80 >> 32;
	res.mant0 = mant80;
	return res;
}

static double fromf80(F80 f80)
{
	int sign = f80.high >> 15;
	int exp = f80.high & 0x7fff;
	uint64_t mant80 = f80.mant1;
	mant80 = (mant80 << 32) | f80.mant0;

	uint64_t mant64;
	if (exp == 0) {
		// f80 subnormal/zero => f64 zero
		mant64 = 0;
	} else if (exp == 0x7fff) {
		// inf or nan
		exp = (1 << 11) - 1;
		mant64 = mant80 >> 11;
		if (mant64 == 0 && mant80 != 0)
			mant64 = 1;
	} else {
		// normal
		exp += BIAS64 - BIAS80;
		if (exp <= -52) {
			// => f64 zero
			exp = 0;
			mant64 = 0;
		} else if (exp <= 0) {
			// => f64 subnormal
			mant64 = mant80 >> (12 - exp);
			exp = 0;
		} else if (exp >= (1 << 11) - 1) {
			// => f64 inf
			exp = (1 << 11) - 1;
			mant64 = 0;
		} else {
			mant64 = mant80 >> 11;
			mant64 &= ((uint64_t) 1 << 52) - 1;
		}
	}

	uint64_t res = ((uint64_t) sign << 63) | ((uint64_t) exp << 52) | mant64;
	union union64 u = { .i = res };
	return u.f;
}
#else
// if USE_FLOAT80 is defined, we have native f80 support (e.g. x87)
#include <tgmath.h>

union union80 {
	__float80 f;
	F80 f80;
};

static F80 tof80(long double val)
{
	union union80 u = { .f = val };
	return u.f80;
}

static long double fromf80(F80 f80)
{
	union union80 u = { .f80 = f80 };
	return u.f;
}

#define double long double
#define sincos sincosl
#endif

typedef union {
	uint32_t u32v[4];
	uint64_t u64v[2];
	float f32v[4];
	double f64v[2];

	uint16_t u16v[8];
	uint8_t u8v[16];
	int64_t s64v[2];
	int32_t s32v[4];
	int16_t s16v[8];
	int8_t s8v[16];
} UXMM;

struct FPU {
	u16 cw, sw;
	unsigned int top;

	double st[8];
	F80 rawst[8];
	u8 rawtagr;
	u8 rawtagw;
	u8 empty; /* bit i describes logical ST(i), independent of its cached representation */
#ifdef T386_FPU_SINGLES	/* registers a host's quick ways keep as singles: sb[i] exactly, st[i] maybe not */
	u8 sv;
	u32 sb[8];
#endif

#ifdef I386_ENABLE_SSE
	u32 mxcsr;
#ifndef USE_AMD64
	UXMM xmm[8];
#else
	UXMM xmm[16];
#endif
#endif
};

static u16 getsw(FPU *fpu)
{
	return (fpu->sw & 0xc7ff) | (fpu->top << 11);
}

static void setsw(FPU *fpu, u16 sw)
{
	fpu->sw = sw;
	fpu->top = (sw >> 11) & 7;
}

void fpu_reset(FPU *fpu)
{
	fpu->cw = 0x37f;
	fpu->sw = 0;
	fpu->top = 0;
	fpu->empty = 0xff;
}

FPU *fpu_new()
{
	FPU *fpu = malloc(sizeof(FPU));
	memset(fpu, 0, sizeof(FPU));
	fpu_reset(fpu);
	return fpu;
}

void fpu_delete(FPU *fpu)
{
	free(fpu);
}

static double fpget(FPU *fpu, int i)
{
	unsigned int idx = (fpu->top + i) & 7;
	unsigned int mask = 1 << idx;
#ifdef T386_FPU_SINGLES
	if (fpu->sv & mask)	/* (kept as a single still: the same value) */
		return fpu->st[idx] = T386_FPU_SINGLES(fpu->sb[idx]);
#endif
	if (!(fpu->rawtagr & mask) && !(fpu->rawtagw & mask)) {
		fpu->st[idx] = fromf80(fpu->rawst[idx]);
		fpu->rawtagr |= mask;
	}
	return fpu->st[idx];
}

static void fpset(FPU *fpu, int i, double val)
{
	unsigned int idx = (fpu->top + i) & 7;
	unsigned int mask = 1 << idx;
	fpu->st[idx] = val;
	fpu->rawtagw |= mask;
#ifdef T386_FPU_SINGLES
	fpu->sv &= ~mask;
#endif
}

static void fpsetraw(FPU *fpu, int i, F80 v)
{
	unsigned int idx = (fpu->top + i) & 7;
	unsigned int mask = 1 << idx;
	fpu->rawst[idx] = v;
	fpu->rawtagr &= ~mask;
	fpu->rawtagw &= ~mask;
#ifdef T386_FPU_SINGLES
	fpu->sv &= ~mask;
#endif
}

static const F80 fpindef = { 0, 0xc0000000, 0xffff };

static void fpstack_fault(FPU *fpu, bool overflow)
{
	fpu->sw = (fpu->sw & ~0x200) | 0x41 | (overflow ? 0x200 : 0);
}

static void fppush_slot(FPU *fpu)
{
	fpu->top = (fpu->top - 1) & 7;
	fpu->empty <<= 1;
}

static void fppushraw(FPU *fpu, F80 v)
{
	if (!(fpu->empty & 0x80)) {
		fpstack_fault(fpu, true);
		v = fpindef;
	}
	fppush_slot(fpu);
	fpsetraw(fpu, 0, v);
}

static void fppush(FPU *fpu, double val)
{
	if (!(fpu->empty & 0x80)) {
		fppushraw(fpu, fpindef);
		return;
	}
	fppush_slot(fpu);
	fpset(fpu, 0, val);
}

/* FILD m64 keeps the integer's exact 80 bits in rawst (as FRSTOR does), and FISTP m64 stores the integer from
 * there while no instruction has written the register since: through a double (53 bits) 64-bit integers lost
 * their low bits, and memory moved 8 bytes at a time with FILD/FISTP came out changed. */
static void fppushi64(FPU *fpu, int64_t v)
{
	F80 r = { 0, 0, 0 };
	if (v != 0) {
		uint64_t m = v < 0 ? -(uint64_t) v : (uint64_t) v;
		int lz = __builtin_clzll(m);
		m <<= lz;
		r.high = (v < 0 ? 0x8000 : 0) | (16383 + 63 - lz);
		r.mant1 = m >> 32;
		r.mant0 = m;
	}
	fppushraw(fpu, r);
}

static bool fpgetraw(FPU *fpu, int i, F80 *v)
{
	unsigned int idx = (fpu->top + i) & 7;
	if (fpu->rawtagw & (1 << idx))
		return false;
	*v = fpu->rawst[idx];
	return true;
}

/* FST/FSTP to a register move its full value, even after a read cached a double. */
static void fpstore_reg(FPU *fpu, int i)
{
	F80 v;
	if (fpu->empty & 1) {
		fpstack_fault(fpu, false);
		fpsetraw(fpu, i, fpindef);
	} else if (fpgetraw(fpu, 0, &v))
		fpsetraw(fpu, i, v);
	else
		fpset(fpu, i, fpget(fpu, 0));
	fpu->empty &= ~(1u << i);
}

static int swapbits(int v, int i, int j)
{
	if (((v >> i) ^ (v >> j)) & 1) {
		return v ^ ((1 << i) | (1 << j));
	}
	return v;
}

static void fpxch(FPU *fpu, int i, int j)
{
	if (fpu->empty & ((1u << i) | (1u << j))) {
		fpstack_fault(fpu, false);
		if (fpu->empty & (1u << i)) fpsetraw(fpu, i, fpindef);
		if (fpu->empty & (1u << j)) fpsetraw(fpu, j, fpindef);
		fpu->empty &= ~((1u << i) | (1u << j));
	}
	unsigned int ii = (fpu->top + i) & 7;
	unsigned int jj = (fpu->top + j) & 7;
	F80 f80;
	double f64;
	f80 = fpu->rawst[ii];
	f64 = fpu->st[ii];
	fpu->rawst[ii] = fpu->rawst[jj];
	fpu->st[ii] = fpu->st[jj];
	fpu->rawst[jj] = f80;
	fpu->st[jj] = f64;
	fpu->rawtagr = swapbits(fpu->rawtagr, ii, jj);
	fpu->rawtagw = swapbits(fpu->rawtagw, ii, jj);
#ifdef T386_FPU_SINGLES
	u32 b = fpu->sb[ii];
	fpu->sb[ii] = fpu->sb[jj];
	fpu->sb[jj] = b;
	fpu->sv = swapbits(fpu->sv, ii, jj);
#endif
}

static void fppop(FPU *fpu)
{
	fpu->top = (fpu->top + 1) & 7;
	fpu->empty = (fpu->empty >> 1) | 0x80;
}

/* A host conversion can replace any NaN with its positive canonical NaN.
 * Widen the guest sign and payload explicitly, quieting a signaling input. */
static double fp32_to_double(u32 bits)
{
	union union32 single = { .i = bits };
	if ((bits & 0x7fffffff) <= 0x7f800000)
		return single.f;
	union union64 wide = { .i = (uint64_t) (bits >> 31) << 63 | UINT64_C(0x7ff8000000000000) |
		(uint64_t) (bits & 0x7fffff) << 29 };
	return wide.f;
}

static bool fploadf32(void *cpu, int seg, uword addr, double *res)
{
	u32 bits;
	if (!cpu_load32(cpu, seg, addr, &bits))
		return false;
	*res = fp32_to_double(bits);
	return true;
}

static bool fploadf64(void *cpu, int seg, uword addr, double *res)
{
	u32 v1, v2;
	if(!cpu_load32(cpu, seg, addr, &v1))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &v2))
		return false;
	uint64_t v = v2;
	v = (v << 32) | v1;
	union union64 u = { .i = v };
	*res = u.f;
	return true;
}

static bool fploadi16(void *cpu, int seg, uword addr, double *res)
{
	u16 v;
	if(!cpu_load16(cpu, seg, addr, &v))
		return false;
	*res = (s16) v;
	return true;
}

static bool fploadi32(void *cpu, int seg, uword addr, double *res)
{
	u32 v;
	if(!cpu_load32(cpu, seg, addr, &v))
		return false;
	*res = (s32) v;
	return true;
}

static int bcd100(u8 b)
{
	return b - (6 * (b >> 4));
}

static bool fploadbcd(FPU *fpu, void *cpu, int seg, uword addr)
{
	u32 lo, mi;
	u16 hi;
	if(!cpu_load32(cpu, seg, addr, &lo))
		return false;
	if(!cpu_load32(cpu, seg, addr + 4, &mi))
		return false;
	if(!cpu_load16(cpu, seg, addr + 8, &hi))
		return false;

	/* Nine digit pairs, most significant pair at byte 8. The last byte
	 * contains only the sign. All 18 digits fit in the x87 significand. */
	uint64_t val = bcd100(hi);
	for (int shift = 24; shift >= 0; shift -= 8)
		val = val * 100 + bcd100(mi >> shift);
	for (int shift = 24; shift >= 0; shift -= 8)
		val = val * 100 + bcd100(lo >> shift);
	fppushi64(fpu, val);
	fpu->rawst[fpu->top].high |= hi & 0x8000;  /* includes negative zero */
	return true;
}

/* val rounded to single precision in the x87 rounding mode rc (0 nearest, 1 down, 2 up, 3 toward zero) */
static float f32_round(double x, int rc)
{
	union union32 single = { .f = x };
	if ((single.i & 0x7fffffff) > 0x7f800000) {
		F80 src = tof80(x);
		single.i = ((u32) (src.high >> 15) << 31) | 0x7fc00000 | ((src.mant1 >> 8) & 0x7fffff);
		return single.f;
	}
	float f = single.f;
	if (rc == 0 || (double) f == x)
		return f;
	bool above = (double) f > x;
	if ((rc == 1 && above) || (rc == 2 && !above) || (rc == 3 && (x >= 0 ? above : !above)))
		f = nextafterf(f, rc == 1 ? -INFINITY : rc == 2 ? INFINITY : 0.0f);
	return f;
}

/* an arithmetic result in the precision control's precision: single rounds the significand to 24 bits in the
   rounding mode, keeping the wider exponent range of the register. */
static double fpprec(FPU *fpu, double x)
{
	if ((fpu->cw & 0x300) != 0 || sizeof(x) != 8)
		return x;
	union { double d; uint64_t u; } v = { .d = x };
	const unsigned e = (v.u >> 52) & 0x7ff;
	const uint64_t half = 1ull << 28, drop = v.u & (2 * half - 1);
	if (e == 0x7ff || e == 0 || drop == 0)   /* inf, NaN, zero and denormals, exact */
		return x;
	const uint64_t keep = v.u - drop;
	const bool neg = v.u >> 63;
	bool up;
	switch ((fpu->cw >> 10) & 3) {
	case 0: up = drop > half || (drop == half && (keep >> 29) & 1); break;
	case 1: up = neg; break;
	case 2: up = !neg; break;
	default: up = false; break;
	}
	v.u = keep + (up ? 2 * half : 0);   /* (a carry runs on into the exponent, as it should) */
	return v.d;
}

/* x is the host's nearest binary64 sum. At a 24-bit rounding boundary its
 * discarded part matters: round-to-odd at binary64 before rounding to 24. */
static double fpsum24(FPU *fpu, int group, double a, double b, double x)
{
	if (group == 4)
		b = -b;  /* a - b */
	if (group == 5)
		a = -a;  /* b - a */

	union union64 sum = { .f = x };
	unsigned exp = (sum.i >> 52) & 0x7ff;
	if (exp == 0x7ff)
		return x;
	if (x == 0) {
		if (signbit(a) != signbit(b) && ((fpu->cw >> 10) & 3) == 1)
			return -0.0;
		return x;
	}
	/* A subnormal sum of binary64 operands is exact. Normalize before
	 * limiting its significand to 24 bits, then undo the scaling. */
	if (exp == 0)
		return fpprec(fpu, x * 0x1p54) * 0x1p-54;
	if ((sum.i & 0xfffffff) == 0) {  /* a 24-bit value or a midpoint */
		/* FastTwoSum: subtract the larger addend first, exactly. */
		double tail = fabs(a) >= fabs(b) ? b - (x - a) : a - (x - b);
		if (tail != 0) {
			if ((tail > 0) == (x > 0))
				sum.i++;
			else
				sum.i--;
		}
	}
	return fpprec(fpu, sum.f);
}

/* FMUL, FDIV or FDIVR at PC=24. Only a binary64 value on a rounding
 * boundary can have lost which side the exact result lies on. Normalize
 * extreme results too, so host underflow cannot discard significant bits. */
static double fpproduct24(FPU *fpu, int group, double a, double b, double x)
{
	union union64 result = { .f = x };
	unsigned exp = (result.i >> 52) & 0x7ff;
	if (exp > 1 && exp < 0x7ff && (result.i & 0xfffffff))
		return fpprec(fpu, x);
	if (!isfinite(a) || !isfinite(b) || a == 0 || b == 0)
		return x;

	int ea, eb;
	bool mul = group == 1;
	double left = frexp(fabs(group == 7 ? b : a), &ea);
	double right = frexp(fabs(group == 7 ? a : b), &eb);
	union union64 scaled = { .f = mul ? left * right : left / right };
	if ((scaled.i & 0xfffffff) == 0) {
		/* In units of 2^-53 the operands, and a 24-bit value or midpoint,
		 * are integers. Compare left*right with scaled for a product, or
		 * left with scaled*right for a quotient, in units of 2^-106.
		 * The exact difference is at most half a binary64 ulp times 2^106
		 * (less than 2^54 here). Its low 64 bits therefore give its sign,
		 * even though the individual products wrap. */
		uint64_t l = (uint64_t) (left * 0x1p53);
		uint64_t r = (uint64_t) (right * 0x1p53);
		uint64_t c = (uint64_t) (scaled.f * 0x1p53);
		uint64_t diff = mul ? l * r - (c << 53) : (l << 53) - c * r;
		if (diff)
			scaled.i = (diff >> 63) ? scaled.i - 1 : scaled.i + 1;
	}
	double rounded = fpprec(fpu, copysign(scaled.f, x));
	return ldexp(rounded, mul ? ea + eb : ea - eb);
}

/* a NaN result as the x87 makes it: an operand's NaN, made quiet, or the "real indefinite" (negative) one (hosts
   give their own: RISC-V's is positive, without the operand's sign) */
static double fpnan(double c, double a, double b)
{
	if (!isnan(c))
		return c;
	union { double d; uint64_t u; } v;
	v.d = isnan(a) ? a : isnan(b) ? b : 0;
	v.u = isnan(a) || isnan(b) ? v.u | (1ull << 51) : 0xfff8000000000000ull;
	return sizeof(double) == 8 ? v.d : c;
}

/* Compare the exact product a*b with c (all positive, finite binary64).
 * Normalize so the host multiply cannot overflow or underflow. */
static int fp_product_cmp(double a, double b, double c)
{
	int ea, eb, ec;
	double x = frexp(a, &ea), y = frexp(b, &eb), z = frexp(c, &ec);
	int shift = ec - ea - eb;
	/* x*y lies in [1/4, 1); z is in [1/2, 1). */
	if (shift < -1) return 1;
	if (shift > 0) return -1;
	double target = shift ? z * 0.5 : z;
	double product = x * y;
	if (product != target)
		return product > target ? 1 : -1;

	/* The rounded product equals the target. In units of 2^-106 the
	 * difference fits in 53 bits, so its low word gives its exact sign. */
	uint64_t mx = (uint64_t) (x * 0x1p53), my = (uint64_t) (y * 0x1p53);
	uint64_t mz = (uint64_t) (z * 0x1p53);
	uint64_t diff = mx * my - (mz << (53 + shift));
	return diff == 0 ? 0 : (diff >> 63) ? -1 : 1;
}

/* side is the sign of exact minus rounded. Step only when RC needs it. */
static double fp_direct_neighbor(unsigned rc, double rounded, int side)
{
	if (side < 0 && (rc == 1 || (rc == 3 && rounded > 0)))
		return nextafter(rounded, -INFINITY);
	if (side > 0 && (rc == 2 || (rc == 3 && rounded < 0)))
		return nextafter(rounded, INFINITY);
	return rounded;
}

static __attribute__((noinline, cold)) double fp_direct53(FPU *fpu, int group, double a, double b, double c)
{
	unsigned rc = (fpu->cw >> 10) & 3;
	if (!isfinite(a) || !isfinite(b) || (group == 6 && b == 0) || (group == 7 && a == 0))
		return c;
	if (isinf(c))  /* finite exact result exceeded the binary64 range */
		return fp_direct_neighbor(rc, c, c > 0 ? -1 : 1);

	int side;
	if (group == 0 || group == 4 || group == 5) {
		/* FastTwoSum recovers the exact residual with the larger addend first. */
		if (group == 4) b = -b;
		if (group == 5) a = -a;
		if (c == 0 && rc == 1 && signbit(a) != signbit(b))
			return -0.0;
		double tail = fabs(a) >= fabs(b) ? b - (c - a) : a - (c - b);
		side = (tail > 0) - (tail < 0);
	} else {
		if (a == 0 || b == 0) return c;
		if (c == 0) side = 1;  /* nonzero magnitude rounded to zero */
		else if (group == 1) side = fp_product_cmp(fabs(a), fabs(b), fabs(c));
		else if (group == 6) side = -fp_product_cmp(fabs(c), fabs(b), fabs(a));
		else side = -fp_product_cmp(fabs(c), fabs(a), fabs(b));
		if (signbit(c)) side = -side;
	}
	return fp_direct_neighbor(rc, c, side);
}

static __attribute__((noinline)) double fp_root_direct53(FPU *fpu, double x, double root)
{
	if (!(x > 0) || !isfinite(x)) return root;
	return fp_direct_neighbor((fpu->cw >> 10) & 3, root, -fp_product_cmp(root, root, x));
}

static double fpsqrt(FPU *fpu, double x)
{
	double root = fpnan(sqrt(x), x, 0);
	if ((fpu->cw & 0x300) != 0 || sizeof(root) != 8) {
		if (sizeof(root) == 8 && (fpu->cw & 0xc00))
			return fp_root_direct53(fpu, x, root);
		return root;
	}
	union union64 r = { .f = root };
	if ((r.i & 0xfffffff) == 0 && x > 0 && isfinite(x)) {
		/* A 24-bit value or midpoint has at most 25 significand bits.
		 * Its square is exact in binary64 after scaling to a safe exponent.
		 * Recover the side of the boundary lost to the host sqrt. */
		int e;
		double m = frexp(root, &e);
		double input = ldexp(x, -2 * e);
		double square = m * m;
		if (input > square)
			r.i++;
		else if (input < square)
			r.i--;
	}
	return fpprec(fpu, r.f);
}

static bool fpstoref32(void *cpu, int seg, uword addr, double val, int rc)
{
	union union32 u = { .f = f32_round(val, rc) };
	u32 v = u.i;
	if (!cpu_store32(cpu, seg, addr, v))
		return false;
	return true;
}

/* Round m / 2^shift (shift >= 1) in the guest mode. At shift 64 the
 * leading bit is the half unit; beyond it every nonzero input is below half. */
static uint64_t fp_round_shift(uint64_t m, int shift, unsigned rc, bool negative)
{
	uint64_t kept = shift < 64 ? m >> shift : 0;
	uint64_t lost = shift < 64 ? m - (kept << shift) : m;
	bool increment = lost && rc == (negative ? 1u : 2u);
	if (rc == 0 && shift <= 64) {
		uint64_t half = UINT64_C(1) << (shift - 1);
		increment = lost > half || (lost == half && (kept & 1));
	}
	return kept + increment;
}

/* Encode a raw x87 significand directly, so guard and sticky bits survive until
 * the memory store applies the guest rounding mode. */
static uint64_t raw_f64_bits(F80 v, unsigned rc)
{
	const uint64_t integer = UINT64_C(1) << 63;
	const uint64_t infinity = UINT64_C(0x7ff) << 52;
	uint64_t sign = (uint64_t)(v.high >> 15) << 63;
	uint64_t m = ((uint64_t)v.mant1 << 32) | v.mant0;
	int exp = v.high & 0x7fff;
	if (exp && !(m & integer))
		return UINT64_C(0xfff8000000000000); /* unsupported encoding: indefinite */
	if (exp == 0x7fff) {
		uint64_t payload = (m & ~integer) >> 11;
		if (m != integer)
			payload |= UINT64_C(1) << 51; /* quiet NaN */
		return sign | infinity | payload;
	}
	if (!m)
		return sign;

	int biased = exp - 16383 + 1023;
	bool away = rc == (sign ? 1u : 2u);
	if (biased >= 2047)
		return sign | (rc == 0 || away ? infinity : infinity - 1);

	/* For subnormal results, include the extra shift in this same rounding.
	 * At shift 64 only the top bit reaches halfway; beyond it none can. */
	int shift = biased > 0 ? 11 : 12 - biased;
	/* The rounded significand includes the implicit bit for normal values. Addition propagates
	 * a carry across the subnormal/normal and finite/infinity boundaries. */
	uint64_t base = biased > 0 ? (uint64_t)(biased - 1) << 52 : 0;
	return sign | (base + fp_round_shift(m, shift, rc, sign != 0));
}

static uint64_t fpstore64_bits(FPU *fpu)
{
	F80 raw;
	unsigned rc = (fpu->cw >> 10) & 3;
	if (fpgetraw(fpu, 0, &raw))
		return raw_f64_bits(raw, rc);
#ifdef USE_FLOAT80
	return raw_f64_bits(tof80(fpget(fpu, 0)), rc);
#else
	union union64 u = { .f = fpget(fpu, 0) };
	return u.i;
#endif
}

static bool fpstoref64(void *cpu, int seg, uword addr, uint64_t v)
{
	if (!cpu_store32(cpu, seg, addr, v))
		return false;
	if (!cpu_store32(cpu, seg, addr + 4, v >> 32))
		return false;
	return true;
}

static bool fpstoref80(void *cpu, int seg, uword addr, double val)
{
	F80 f80 = tof80(val);
	if (!cpu_store32(cpu, seg, addr, f80.mant0))
		return false;
	if (!cpu_store32(cpu, seg, addr + 4, f80.mant1))
		return false;
	if (!cpu_store16(cpu, seg, addr + 8, f80.high))
		return false;
	return true;
}

static double fpround(double x, int rc)
{
	switch (rc) {
	case 0:
		// XXX: we assume `fegetround() == 1` here.
		// In C23, we can use `roundeven()` instead.
		return nearbyint(x);
	case 1:
		return floor(x);
	case 2:
		return ceil(x);
	case 3:
		return trunc(x);
	}
	return x;
}

static F80 fpvalue80(FPU *fpu, int i)
{
	F80 v;
	if (!fpgetraw(fpu, i, &v)) v = tof80(fpget(fpu, i));
	return v;
}

/* Round the full source once. The indefinite bit pattern is also the valid
 * signed minimum, so carry the exception separately from the stored bits. */
static uint64_t fp_integer_bits(FPU *fpu, int width, unsigned rc, u16 *flags)
{
	F80 v = fpvalue80(fpu, 0);
	uint64_t m = (uint64_t)v.mant1 << 32 | v.mant0;
	int exp = v.high & 0x7fff;
	bool negative = v.high >> 15;
	uint64_t limit = UINT64_C(1) << (width - 1);
	uint64_t mag = m;
	bool inexact = false;
	if (exp <= 16383 + width - 1 && (!exp || (m >> 63))) {
		int shift = 16383 + 63 - (exp ? exp : 1);
		if (shift > 0) {
			mag = fp_round_shift(m, shift, rc, negative);
			inexact = shift >= 64 ? m != 0 : (m << (64 - shift)) != 0;
		}
		if (mag < limit || (negative && mag == limit)) {
			*flags = inexact ? 0x20 : 0;
			return negative ? -mag : mag;
		}
	}
	*flags = 1;
	return limit;
}

static bool fpstore_integer(FPU *fpu, void *cpu, int seg, uword addr, int width, int group)
{
	unsigned rc = group == 1 ? 3 : (fpu->cw >> 10) & 3; /* FISTTP truncates */
	u16 flags;
	uint64_t bits = fp_integer_bits(fpu, width, rc, &flags);
	if (width == 16) {
		if (!cpu_store16(cpu, seg, addr, bits)) return false;
	} else {
		if (!cpu_store32(cpu, seg, addr, bits)) return false;
		if (width == 64 && !cpu_store32(cpu, seg, addr + 4, bits >> 32)) return false;
	}
	fpu->sw |= flags;
	if (group != 2) fppop(fpu);
	return true;
}

static bool fpstorebcd(FPU *fpu, void *cpu, int seg, uword addr)
{
	F80 raw;
	if (!fpgetraw(fpu, 0, &raw))
		raw = tof80(fpget(fpu, 0));

	const uint64_t limit = UINT64_C(1000000000000000000);
	uint64_t m = (uint64_t)raw.mant1 << 32 | raw.mant0;
	int exp = raw.high & 0x7fff;
	bool negative = (raw.high >> 15) != 0;
	uint64_t magnitude = limit;
	/* 10^18 lies in [2^59, 2^60). Check the decimal limit after rounding.
	 * A nonzero exponent with no integer bit is an unsupported encoding. */
	if (exp <= 16383 + 59 && (!exp || (m >> 63))) {
		unsigned rc = (fpu->cw >> 10) & 3;
		magnitude = fp_round_shift(m, 16383 + 63 - (exp ? exp : 1), rc, negative);
	}

	u8 bytes[10] = {0};
	if (magnitude >= limit) {
		bytes[7] = 0xc0;
		bytes[8] = bytes[9] = 0xff;  /* packed-decimal indefinite */
	} else {
		for (int i = 0; i < 9; i++) {
			unsigned pair = magnitude % 100;
			bytes[i] = (pair / 10 << 4) | (pair % 10);
			magnitude /= 100;
		}
		bytes[9] = negative ? 0x80 : 0;  /* also when rounded to zero */
	}
	for (int i = 0; i < 10; i++)
		if (!cpu_store8(cpu, seg, addr + i, bytes[i]))
			return false;
	return true;
}

enum {
	C0 = 0x100,
	C1 = 0x200,
	C2 = 0x400,
	C3 = 0x4000,
};

static void fpindef_reg(FPU *fpu, unsigned d)
{
	fpsetraw(fpu, d, fpindef);
	fpu->empty &= ~(1u << d);
}

static void fparith_fault(FPU *fpu, int group, unsigned d)
{
	fpstack_fault(fpu, false);
	if (group == 2 || group == 3) {
		fpu->sw |= C0 | C2 | C3;
		if (group == 3) fppop(fpu);
	} else {
		fpindef_reg(fpu, d);
	}
}

static void fparith(FPU *fpu, int group, unsigned int d, double a, double b)
{
	double c;
#ifdef T386_FPARITH_FAST	/* a quicker way to the same result (a host's single precision), if it has one */
	if (T386_FPARITH_FAST(fpu, group, d, a, b))
		return;
#endif
	switch (group) {
	case 0: // FADD
		c = a + b;
		break;
	case 1: // FMUL
		c = a * b;
		break;
	case 2: // FCOM
	case 3: // FCOMP
		if (isunordered(a, b)) {
			fpu->sw |= C0 | C2 | C3;
		} else if (a == b) {
			fpu->sw |= C3;
			fpu->sw &= ~(C0 | C2);
		} else if (a < b) {
			fpu->sw |= C0;
			fpu->sw &= ~(C2 | C3);
		} else {
			fpu->sw &= ~(C0 | C2 | C3);
		}
		break;
	case 4: // FSUB
		c = a - b;
		break;
	case 5: // FSUBR
		c = b - a;
		break;
	case 6: // FDIV
		c = a / b;
		break;
	case 7: // FDIVR
		c = b / a;
		break;
	default:
		assert(false);
	}
	if (group == 3) {
		fppop(fpu);
	} else if (group != 2) {
		c = fpnan(c, a, b);
		if ((fpu->cw & 0x300) == 0 && sizeof(c) == 8) {
			if (group == 0 || group == 4 || group == 5)
				c = fpsum24(fpu, group, a, b, c);
			else
				c = fpproduct24(fpu, group, a, b, c);
		} else if (sizeof(c) == 8 && (fpu->cw & 0xc00)) {
			c = fp_direct53(fpu, group, a, b, c);
		}
		fpset(fpu, d, c);
	}
}

static void fparith_mem(FPU *fpu, int group, double operand)
{
	if (fpu->empty & 1) fparith_fault(fpu, group, 0);
	else fparith(fpu, group, 0, fpget(fpu, 0), operand);
}

static void fparith_reg(FPU *fpu, int group, unsigned i, unsigned d)
{
	if (fpu->empty & (1 | (1u << i))) fparith_fault(fpu, group, d);
	else fparith(fpu, group, d, fpget(fpu, 0), fpget(fpu, i));
}

static unsigned fptag(F80 v)
{
	unsigned exp = v.high & 0x7fff;
	if (!exp && !(v.mant0 | v.mant1)) return 1;
	return exp && exp != 0x7fff && (v.mant1 >> 31) ? 0 : 2;
}

static u16 fptags(FPU *fpu)
{
	u16 tags = 0;
	for (int i = 0; i < 8; i++) {
		unsigned tag = fpu->empty & (1 << i) ? 3 : fptag(fpvalue80(fpu, i));
		tags |= tag << (2 * ((fpu->top + i) & 7));
	}
	return tags;
}

struct FPEnv { u16 cw, sw, tags; };

static bool fpreadenv(void *cpu, bool opsz16, int seg, uword addr, struct FPEnv *env)
{
	unsigned stride = opsz16 ? 2 : 4;
	return cpu_load16(cpu, seg, addr, &env->cw) &&
	       cpu_load16(cpu, seg, addr + stride, &env->sw) &&
	       cpu_load16(cpu, seg, addr + 2 * stride, &env->tags);
}

static void fploadenv(FPU *fpu, const struct FPEnv *env)
{
	fpu->cw = env->cw;
	setsw(fpu, env->sw);
	fpu->empty = 0;
	for (int i = 0; i < 8; i++)
		if (((env->tags >> (2 * ((fpu->top + i) & 7))) & 3) == 3)
			fpu->empty |= 1 << i;
}

static bool fpwriteenv(FPU *fpu, void *cpu, bool opsz16, int seg, uword addr)
{
	if (opsz16)
		return cpu_store16(cpu, seg, addr, fpu->cw) &&
		       cpu_store16(cpu, seg, addr + 2, getsw(fpu)) &&
		       cpu_store16(cpu, seg, addr + 4, fptags(fpu));
	return cpu_store32(cpu, seg, addr, fpu->cw) &&
	       cpu_store32(cpu, seg, addr + 4, getsw(fpu)) &&
	       cpu_store32(cpu, seg, addr + 8, fptags(fpu));
}

/* Keep the temporary register image off the ordinary arithmetic path. */
static __attribute__((noinline)) bool fprestore(FPU *fpu, void *cpu, bool opsz16, int seg, uword addr)
{
	struct FPEnv env;
	if (!fpreadenv(cpu, opsz16, seg, addr, &env))
		return false;
	uword start = addr + (opsz16 ? 14 : 28);
	F80 regs[8];
	for (int j = 0; j < 8; j++, start += 10) {
		if (!cpu_load32(cpu, seg, start, &regs[j].mant0) ||
		    !cpu_load32(cpu, seg, start + 4, &regs[j].mant1) ||
		    !cpu_load16(cpu, seg, start + 8, &regs[j].high))
			return false;
	}
	/* The image starts with ST(0), relative to the restored TOP. */
	fploadenv(fpu, &env);
	for (int j = 0; j < 8; j++)
		fpsetraw(fpu, j, regs[j]);
	return true;
}

/* Only commit the stack fault and optional pop after the complete store succeeds. */
static bool fpstore_empty(FPU *fpu, void *cpu, int op, int group, int seg, uword addr)
{
	bool ok;
	if ((op == 3 && group == 7) || (op == 7 && group == 6)) /* m80 or packed BCD */
		ok = cpu_store32(cpu, seg, addr, 0) && cpu_store32(cpu, seg, addr + 4, 0xc0000000) &&
		     cpu_store16(cpu, seg, addr + 8, 0xffff);
	else if (op == 1)
		ok = cpu_store32(cpu, seg, addr, 0xffc00000);
	else if (op == 3)
		ok = cpu_store32(cpu, seg, addr, 0x80000000);
	else if (op == 7 && group <= 3)
		ok = cpu_store16(cpu, seg, addr, 0x8000);
	else {
		bool real = op == 5 && group != 1;
		ok = cpu_store32(cpu, seg, addr, 0) &&
		     cpu_store32(cpu, seg, addr + 4, real ? 0xfff80000 : 0x80000000);
	}
	if (!ok) return false;
	fpstack_fault(fpu, false);
	if (group != 2) fppop(fpu);
	return true;
}

bool fpu_exec2(FPU *fpu, void *cpu, bool opsz16, int op, int group, int seg, uword addr)
{
	double a;
	if ((op & 1) && (fpu->empty & 1) &&
	    (group == 2 || group == 3 || (group == 1 && op != 1) ||
	     (group == 7 && (op == 3 || op == 7)) || (group == 6 && op == 7)))
		return fpstore_empty(fpu, cpu, op, group, seg, addr);
	switch (op) {
	case 0: {
		double b;
		if (!fploadf32(cpu, seg, addr, &b)) {
			return false;
		}
		fparith_mem(fpu, group, b);
		break;
	}
	case 1: {
		switch (group) {
		case 0: { // FLD float32
			if (!fploadf32(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 2: { // FST float32
			a = fpget(fpu, 0);
			if (!fpstoref32(cpu, seg, addr, a, (fpu->cw >> 10) & 3)) {
				return false;
			}
			break;
		}
		case 3: { // FSTP float32
			a = fpget(fpu, 0);
			if (!fpstoref32(cpu, seg, addr, a, (fpu->cw >> 10) & 3)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 4: { // FLDENV
			struct FPEnv env;
			if (!fpreadenv(cpu, opsz16, seg, addr, &env)) return false;
			fploadenv(fpu, &env);
			break;
		}
		case 5: // FLDCW
			if(!cpu_load16(cpu, seg, addr, &(fpu->cw)))
				return false;
			break;
		case 6: // FNSTENV
			return fpwriteenv(fpu, cpu, opsz16, seg, addr);
		case 7: // FNSTCW
			if(!cpu_store16(cpu, seg, addr, fpu->cw))
				return false;
			break;
		}
		break;
	}
	case 2: {
		double b;
		bool r = fploadi32(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith_mem(fpu, group, b);
		break;
	}
	case 3:
		switch (group) {
		case 0: { // FILD int32
			if (!fploadi32(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: // FISTTP int32
		case 2: // FIST int32
		case 3: // FISTP int32
			return fpstore_integer(fpu, cpu, seg, addr, 32, group);
		case 4:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 5: { // FLD float80
			F80 f80;
			if (!cpu_load32(cpu, seg, addr, &f80.mant0) || !cpu_load32(cpu, seg, addr + 4, &f80.mant1) ||
			    !cpu_load16(cpu, seg, addr + 8, &f80.high))
				return false;
			fppushraw(fpu, f80);
			break;
		}
		case 6:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 7: { // FSTP float80
			F80 f80;
			if (fpgetraw(fpu, 0, &f80)) {
				if (!cpu_store32(cpu, seg, addr, f80.mant0) || !cpu_store32(cpu, seg, addr + 4, f80.mant1) ||
				    !cpu_store16(cpu, seg, addr + 8, f80.high))
					return false;
				fppop(fpu);
				break;
			}
			a = fpget(fpu, 0);
			if (!fpstoref80(cpu, seg, addr, a)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		}
		break;
	case 4: {
		double b;
		bool r = fploadf64(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith_mem(fpu, group, b);
		break;
	}
	case 5:
		switch (group) {
		case 0: { // FLD float64
			if (!fploadf64(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: // FISTTP int64
			return fpstore_integer(fpu, cpu, seg, addr, 64, group);
		case 2: { // FST float64
			if (!fpstoref64(cpu, seg, addr, fpstore64_bits(fpu))) {
				return false;
			}
			break;
		}
		case 3: { // FSTP float64
			if (!fpstoref64(cpu, seg, addr, fpstore64_bits(fpu))) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 4: // FRSTOR
			return fprestore(fpu, cpu, opsz16, seg, addr);
		case 5:
			cpu_setexc(cpu, 6, 0);
			return false;
		case 6: { // FNSAVE
			if (!fpwriteenv(fpu, cpu, opsz16, seg, addr)) return false;
			uword start = addr + (opsz16 ? 14 : 28);
			for (int j = 0; j < 8; j++, start += 10) {
				F80 reg = fpvalue80(fpu, j);
				if (!cpu_store32(cpu, seg, start, reg.mant0) ||
				    !cpu_store32(cpu, seg, start + 4, reg.mant1) ||
				    !cpu_store16(cpu, seg, start + 8, reg.high))
					return false;
			}
			fpu_reset(fpu);
			break;
		}
		case 7: // FNSTSW
			if (!cpu_store16(cpu, seg, addr, getsw(fpu)))
				return false;
			break;
		}
		break;
	case 6: {
		double b;
		bool r = fploadi16(cpu, seg, addr, &b);
		if (!r)
			return false;
		fparith_mem(fpu, group, b);
		break;
	}
	case 7:
		switch (group) {
		case 0: { // FILD int16
			if (!fploadi16(cpu, seg, addr, &a)) {
				return false;
			}
			fppush(fpu, a);
			break;
		}
		case 1: // FISTTP int16
		case 2: // FIST int16
		case 3: // FISTP int16
			return fpstore_integer(fpu, cpu, seg, addr, 16, group);
		case 4: { // FBLD
			if (!fploadbcd(fpu, cpu, seg, addr))
				return false;
			break;
		}
		case 5: { // FILD int64
			u32 lo, hi;
			if (!cpu_load32(cpu, seg, addr, &lo) || !cpu_load32(cpu, seg, addr + 4, &hi))
				return false;
			fppushi64(fpu, (int64_t) ((uint64_t) hi << 32 | lo));
			break;
		}
		case 6: { // FBSTP
			if (!fpstorebcd(fpu, cpu, seg, addr)) {
				return false;
			}
			fppop(fpu);
			break;
		}
		case 7: // FISTP int64
			return fpstore_integer(fpu, cpu, seg, addr, 64, group);
		}
		break;
	}
	return true;
}

#define PI		3.141592653589793238462L
#define L2E		1.4426950408889634073605L
#define L2T		3.3219280948873623478693L
#define LN2		0.69314718055994530941683L
#define LG2		0.30102999566398119521379L

enum {
	CF = 0x1,
	PF = 0x4,
	AF = 0x10,
	ZF = 0x40,
	SF = 0x80,
	OF = 0x800,
};

static bool cmov_cond(FPU *fpu, void *cpu, int i)
{
	uword flags = cpu_getflags(cpu);
	switch(i) {
	case 0x0: return flags & CF;
	case 0x1: return flags & ZF;
	case 0x2: return flags & (CF | ZF);
	case 0x3: return flags & PF;
	default: assert(false);
	}
}

static void ucomi(FPU *fpu, void *cpu, int i)
{
	if (fpu->empty & (1 | (1u << i))) {
		fpstack_fault(fpu, false);
		cpu_setflags(cpu, ZF | PF | CF, OF | SF | AF);
		return;
	}
	double a = fpget(fpu, 0);
	double b = fpget(fpu, i);
	if (isunordered(a, b)) {
		cpu_setflags(cpu, ZF | PF | CF, 0);
	} else if (a == b) {
		cpu_setflags(cpu, ZF, PF | CF);
	} else if (a < b) {
		cpu_setflags(cpu, CF, ZF | PF);
	} else {
		cpu_setflags(cpu, 0, ZF | PF | CF);
	}
}

static bool fptrans_fault(FPU *fpu, int group, unsigned i)
{
	bool push = group == 6 ? i == 2 || i == 4 : i == 3;
	bool pop = i == 1 || (group == 6 && i == 3);
	bool pair = pop || (group == 6 ? i == 5 : i == 0 || i == 5);
	bool missing = fpu->empty & (pair ? 3 : 1);
	if (!missing && !(push && !(fpu->empty & 0x80))) return false;
	fpstack_fault(fpu, !missing);
	fpindef_reg(fpu, pop ? 1 : 0);
	if (push) {
		fppush_slot(fpu);
		fpsetraw(fpu, 0, fpindef);
	}
	if (pop) fppop(fpu);
	return true;
}

bool fpu_exec1(FPU *fpu, void *cpu, int op, int group, unsigned int i)
{
	switch (op) {
	case 0: {
		fparith_reg(fpu, group, i, 0);
		break;
	}
	case 1: {
		double temp, temp2;
		switch (group) {
		case 0: { // FLD
			if (fpu->empty & (1u << i)) {
				fpstack_fault(fpu, false);
				fppush_slot(fpu);
				fpsetraw(fpu, 0, fpindef);
				break;
			}
			F80 f80;
			if (fpgetraw(fpu, i, &f80)) {
				fppushraw(fpu, f80);
				break;
			}
			temp = fpget(fpu, i);
			fppush(fpu, temp);
			break;
		}
		case 1: // FXCH
			fpxch(fpu, i, 0);
			break;
		case 2: // FNOP
			break;
		case 3: // FSTP
			fpstore_reg(fpu, i);
			fppop(fpu);
			break;
		case 4:
			if ((fpu->empty & 1) && (i <= 1 || i == 4 || i == 5)) {
				if (i == 5) {
					fpu->sw = (fpu->sw & ~(C0 | C1 | C2 | C3)) | C0 | C3;
				} else if (i == 4) {
					fparith_fault(fpu, 2, 0);
				} else {
					fpstack_fault(fpu, false);
					fpindef_reg(fpu, 0);
				}
				break;
			}
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: // FCHS
				fpset(fpu, 0, copysign(temp,
						       signbit(temp) ? 1.0 : -1.0));
				break;
			case 1: // FABS
				fpset(fpu, 0, fabs(temp));
				break;
			case 2:
			case 3:
			case 6:
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			case 4: // FTST
				fparith(fpu, 2, 0, temp, 0.0);
				break;
			case 5: // FXAM
				if (signbit(temp)) {
					fpu->sw |= C1;
				} else {
					fpu->sw &= ~C1;
				}
				if(temp == 0.0) {
					fpu->sw |= C3;
					fpu->sw &= ~(C0 | C2);
				} else if (isnan(temp)) {
					fpu->sw |= C0;
					fpu->sw &= ~(C2 | C3);
				} else if (isfinite(temp)) {
					fpu->sw |= C2;
					fpu->sw &= ~(C0 | C3);
				} else {
					fpu->sw |= (C0 | C2);
					fpu->sw &= ~C3;
				}
				break;
			}
			break;
		case 5:
			switch (i) {
			case 0: // FLD1
				fppush(fpu, 1.0);
				break;
			case 1: // FLDL2T
				fppush(fpu, L2T);
				break;
			case 2: // FLDL2E
				fppush(fpu, L2E);
				break;
			case 3: // FLDPI
				fppush(fpu, PI);
				break;
			case 4: // FLDLG2
				fppush(fpu, LG2);
				break;
			case 5: // FLDLN2
				fppush(fpu, LN2);
				break;
			case 6: // FLDZ
				fppush(fpu, 0.0);
				break;
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 6:
			if (i >= 6) {
				int d = i == 6 ? 7 : 1;
				fpu->top = (fpu->top + d) & 7;
				fpu->empty = (fpu->empty >> d) | (fpu->empty << (8 - d));
				fpu->sw &= ~C1;
				break;
			}
			if (fptrans_fault(fpu, group, i)) break;
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: // F2XM1
				/* outside -1..+1 the result is undefined: left as it was, one
				   of an Intel FPU's answers, which CPU detectors check for */
				if (isfinite(temp) && fabs(temp) > 1)
					break;
				fpset(fpu, 0, pow(2.0, temp) - 1);
				break;
			case 1: // FYL2X
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, temp2 * log2(temp));
				fppop(fpu);
				break;
			case 2: // FPTAN
				fpset(fpu, 0, tan(temp));
				fppush(fpu, 1.0);
				fpu->sw &= ~C2;
				break;
			case 3: // FPATAN
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, atan2(temp2, temp));
				fppop(fpu);
				break;
			case 4: { // FXTRACT
				int exp;
				double mant = frexp(temp, &exp);
				mant *= 2;
				exp--;
				fpset(fpu, 0, exp);
				fppush(fpu, mant);
				break;
			}
			case 5: { // FPREM1
				temp2 = fpget(fpu, 1);
				int64_t q = nearbyint(temp / temp2); // TODO: overflow
				fpset(fpu, 0, temp - q * temp2);
				fpu->sw &= ~C2;
				if (q & 1) fpu->sw |= C1; else fpu->sw &= ~C1;
				if (q & 2) fpu->sw |= C3; else fpu->sw &= ~C3;
				if (q & 4) fpu->sw |= C0; else fpu->sw &= ~C0;
				break;
			}
			}
			break;
		case 7:
			if (fptrans_fault(fpu, group, i)) break;
			temp = fpget(fpu, 0);
			switch (i) {
			case 0: { // FPREM
				temp2 = fpget(fpu, 1);
				int64_t q = temp / temp2; // TODO: overflow
				fpset(fpu, 0, temp - q * temp2);
				fpu->sw &= ~C2;
				if (q & 1) fpu->sw |= C1; else fpu->sw &= ~C1;
				if (q & 2) fpu->sw |= C3; else fpu->sw &= ~C3;
				if (q & 4) fpu->sw |= C0; else fpu->sw &= ~C0;
				break;
			}
			case 1: // FYL2XP1
				temp2 = fpget(fpu, 1);
				fpset(fpu, 1, temp2 * log2(1.0 + temp));
				fppop(fpu);
				break;
			case 2: // FSQRT
				fpset(fpu, 0, fpsqrt(fpu, temp));
				break;
			case 3: { // FSINCOS
				double s, c;
#ifdef _GNU_SOURCE
				sincos(temp, &s, &c);
#else
				s = sin(temp);
				c = cos(temp);
#endif
				fpset(fpu, 0, s);
				fppush(fpu, c);
				fpu->sw &= ~C2;
				break;
			}
			case 4: { // FRNDINT
				int rc = (fpu->cw >> 10) & 3;
				fpset(fpu, 0, fpround(temp, rc));
				break;
			}
			case 5: // FSCALE
				fpset(fpu, 0,
				      temp * pow(2.0, trunc(fpget(fpu, 1))));
				break;
			case 6: // FSIN
				fpset(fpu, 0, sin(temp));
				fpu->sw &= ~C2;
				break;
			case 7: // FCOS
				fpset(fpu, 0, cos(temp));
				fpu->sw &= ~C2;
				break;
			}
			break;
		}
		break;
	}
	case 2:
		switch (group) {
		case 5:
			if (i == 1) { // FUCOMPP
				if (fpu->empty & 3) {
					fparith_fault(fpu, 3, 0);
					fppop(fpu);
					break;
				}
				double a = fpget(fpu, 0);
				double b = fpget(fpu, 1);
				if (isunordered(a, b)) {
					fpu->sw |= C0 | C2 | C3;
				} else if (a == b) {
					fpu->sw |= C3;
					fpu->sw &= ~(C0 | C2);
				} else if (a < b) {
					fpu->sw |= C0;
					fpu->sw &= ~(C2 | C3);
				} else {
					fpu->sw &= ~(C0 | C2 | C3);
				}
				fppop(fpu);
				fppop(fpu);
				break;
			}
			cpu_setexc(cpu, 6, 0);
			return false;
		case 0: case 1: case 2: case 3: // FCMOV
			if (fpu->empty & (1 | (1u << i))) {
				fpstack_fault(fpu, false);
				fpindef_reg(fpu, 0);
			} else if (cmov_cond(fpu, cpu, group))
				fpset(fpu, 0, fpget(fpu, i));
			break;
		default:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	case 3:
		switch (group) {
		case 4:
			switch (i) {
			case 0:
			case 1: // 8087 only
			case 4: // FNSETPM
			case 5: // FRSTPM
				/* nothing */
				break;
			case 2: // FNCLEX
				fpu->sw &= ~0x80ff;
				break;
			case 3: // FNINIT
				fpu_reset(fpu);
				break;
			case 6:
			case 7:
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 0: case 1: case 2: case 3: // FCMOV
			if (fpu->empty & (1 | (1u << i))) {
				fpstack_fault(fpu, false);
				fpindef_reg(fpu, 0);
			} else if (!cmov_cond(fpu, cpu, group))
				fpset(fpu, 0, fpget(fpu, i));
			break;
		case 5: // FUCOMI
		case 6: // FCOMI TODO: raise IA
			ucomi(fpu, cpu, i);
			break;
		default:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	case 4: {
		fparith_reg(fpu, group, i, i);
		break;
	}
	case 5: {
		switch (group) {
		case 0: // FFREE
			fpu->empty |= 1u << i;
			break;
		case 1: // FXCH
			fpxch(fpu, i, 0);
			break;
		case 2: // FST
			fpstore_reg(fpu, i);
			break;
		case 3: // FSTP
			fpstore_reg(fpu, i);
			fppop(fpu);
			break;
		case 4: // FUCOM
		case 5: // FUCOMP
		{
			if (fpu->empty & (1 | (1u << i))) {
				fparith_fault(fpu, group == 5 ? 3 : 2, 0);
				break;
			}
			double a = fpget(fpu, 0);
			double b = fpget(fpu, i);
			if (isunordered(a, b)) {
				fpu->sw |= C0 | C2 | C3;
			} else if (a == b) {
				fpu->sw |= C3;
				fpu->sw &= ~(C0 | C2);
			} else if (a < b) {
				fpu->sw |= C0;
				fpu->sw &= ~(C2 | C3);
			} else {
				fpu->sw &= ~(C0 | C2 | C3);
			}
			if (group == 5)
				fppop(fpu);
			break;
		}
		case 6:
		case 7:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	}
	case 6: {
		fparith_reg(fpu, group, i, i);
		fppop(fpu);
		break;
	}
	case 7:
		switch (group) {
		case 0: // FFREEP
			fpu->empty |= 1u << i;
			fppop(fpu);
			break;
		case 1: { // FXCH
			fpxch(fpu, i, 0);
			break;
		}
		case 2: // FSTP
		case 3: { // FSTP
			fpstore_reg(fpu, i);
			fppop(fpu);
			break;
		}
		case 4:
			if (i == 0) { // FNSTSW
				u16 sw = getsw(fpu);
				cpu_setax(cpu, sw);
			} else {
				cpu_setexc(cpu, 6, 0);
				return false;
			}
			break;
		case 5: // FUCOMIP
		case 6: // FCOMIP TODO: raise IA
			ucomi(fpu, cpu, i);
			fppop(fpu);
			break;
		case 7:
			cpu_setexc(cpu, 6, 0);
			return false;
		}
		break;
	}
	return true;
}

#if defined(I386_ENABLE_MMX) || defined(I386_ENABLE_SSE)
#define SIMD_fpu_c
#include "simd.inc"
#undef SIMD_fpu_c
#endif
