/* Unit test of common/constant-arithmetic.h: the corner cases, every 8-bit
   operation against int, and float and double arithmetic against the host's. */
#include <bit>
#include <initializer_list>
#include <string.h>
#include "check.h"
#include "common/constant-arithmetic.h"
#include "common/softfloat.h"

using common::FloatFormat;
using common::FloatOperation;
using common::FloatRounding;
using common::IntegerOperation;
using Op = IntegerOperation;

static uint64_t rng = 0x9e3779b97f4a7c15ull;
static uint64_t next(void) { rng ^= rng << 13; rng ^= rng >> 7; rng ^= rng << 17; return rng; }

static void every_8_bit_operation(bool is_signed)
{
	common::IntegerType t = {8, is_signed};
	for (int x = 0; x < 256; x++)
		for (int y = 0; y < 256; y++) {
			int a = is_signed ? (int8_t)x : x, b = is_signed ? (int8_t)y : y;
			auto check = [&](Op op, int exact) {
				common::IntegerResult r = common::integer_operate(op, t, a, b);
				CHECK(r.value == common::integer_extend(t, (unsigned)exact));
				CHECK(r.overflowed == (is_signed && (exact < -128 || exact > 127)));
				CHECK(!r.trapped);
			};
			check(Op::Add, a + b);
			check(Op::Subtract, a - b);
			if (is_signed) /* an unsigned product overflows nothing */
				check(Op::Multiply, a * b);
			if (b && !(is_signed && b == -1)) {
				check(Op::Divide, a / b);
				check(Op::Remainder, a % b);
			}
			if (check_failures)
				return;
		}
}

static void integers(void)
{
	common::IntegerType i32 = {32, true}, u32 = {32, false}, i128 = {128, true};
	common::Int128 least = static_cast<common::Int128>(((common::UInt128)1 << 127));

	every_8_bit_operation(true);
	every_8_bit_operation(false);
	common::IntegerResult r = common::integer_operate(Op::Divide, i32, INT32_MIN, -1);
	CHECK(r.trapped && r.overflowed && r.value == INT32_MIN);
	r = common::integer_operate(Op::Remainder, i128, least, -1);
	CHECK(r.trapped && !r.overflowed && r.value == 0);
	r = common::integer_operate(Op::Remainder, i32, 7, -1);
	CHECK(!r.trapped && r.value == 0);
	CHECK(common::integer_operate(Op::Divide, u32, 1, 0).trapped);
	r = common::integer_operate(Op::Add, i128, least, -1);
	CHECK(r.overflowed && r.value == static_cast<common::Int128>(~((common::UInt128)1 << 127)));
	r = common::integer_operate(Op::Multiply, i128, least, -1);
	CHECK(r.overflowed && r.value == least);
	r = common::integer_operate(Op::Negate, i32, INT32_MIN, 0);
	CHECK(r.overflowed && r.value == INT32_MIN);
	r = common::integer_operate(Op::Negate, u32, 1, 0);
	CHECK(!r.overflowed && r.value == (common::Int128)UINT32_MAX);
	CHECK(common::integer_operate(Op::Complement, u32, 0, 0).value == (common::Int128)UINT32_MAX);
	CHECK(common::integer_operate(Op::ShiftLeft, i32, 1, 32).trapped);
	CHECK(common::integer_operate(Op::ShiftRight, i32, 1, -1).trapped);
	r = common::integer_operate(Op::ShiftLeft, i32, 1, 31);
	CHECK(!r.overflowed && r.value == INT32_MIN); /* representable in unsigned */
	CHECK(common::integer_operate(Op::ShiftLeft, i32, 2, 31).overflowed);
	CHECK(common::integer_operate(Op::ShiftLeft, i32, -1, 1).overflowed);
	CHECK(common::integer_operate(Op::ShiftRight, i32, -8, 1).value == -4);
	CHECK(common::integer_operate(Op::ShiftRight, u32, -8, 1).value == 0x7ffffffc);
	CHECK(common::integer_compare(common::Comparison::Less, true, -1, 0));
	CHECK(!common::integer_compare(common::Comparison::Less, false, -1, 0));
}

static common::UInt128 q(double d) { return common::softfloat_of_double(d); }

static void host_arithmetic(void)
{
	for (int i = 0; i < 40000 && !check_failures; i++) {
		uint64_t x = next(), y = next();
		if (i & 1) /* near exponents, where rounding shows */
			y = (y & 0x800fffffffffffffull) | (x & 0x7ff0000000000000ull);
		double a, b;
		float fa, fb;
		memcpy(&a, &x, 8), memcpy(&b, &y, 8);
		uint32_t wx = (uint32_t)x, wy = (uint32_t)y;
		memcpy(&fa, &wx, 4), memcpy(&fb, &wy, 4);
		for (int k = 0; k < 4; k++) {
			volatile double d;
			volatile float f;
			switch (k) {
			case 0: d = a + b, f = fa + fb; break;
			case 1: d = a - b, f = fa - fb; break;
			case 2: d = a * b, f = fa * fb; break;
			default: d = a / b, f = fa / fb; break;
			}
			auto op = (FloatOperation)k;
			if (a == a && b == b && d == d)
				CHECK(common::float_operate(op, FloatFormat::Binary64, FloatRounding::NearestEven, q(a), q(b)).value == q(d));
			if (fa == fa && fb == fb && f == f)
				CHECK(common::float_operate(op, FloatFormat::Binary32, FloatRounding::NearestEven, q(fa), q(fb)).value == q(f));
		}
	}
}

static void floats(void)
{
	auto run = [](FloatOperation op, FloatFormat format, double a, double b) {
		return common::float_operate(op, format, FloatRounding::NearestEven, q(a), q(b));
	};
	common::FloatResult r = run(FloatOperation::Divide, FloatFormat::Binary64, 1, 0);
	CHECK(r.divided_by_zero && !r.overflowed && !r.invalid && common::softfloat_is_infinity(r.value));
	r = run(FloatOperation::Divide, FloatFormat::Binary64, 0, 0);
	CHECK(r.invalid && !r.divided_by_zero && r.value == common::softfloat_quiet_nan());
	r = run(FloatOperation::Multiply, FloatFormat::Binary32, 0x1p100, 0x1p100);
	CHECK(r.overflowed && common::softfloat_is_infinity(r.value));
	r = run(FloatOperation::Add, FloatFormat::Binary16, 2048, 1); /* a tie, to even */
	CHECK(r.value == q(2048));
	r = run(FloatOperation::Add, FloatFormat::Binary16, 65504, 16);
	CHECK(r.overflowed);
	r = run(FloatOperation::Add, FloatFormat::BFloat16, 256, 1);
	CHECK(r.value == q(256));
	r = run(FloatOperation::Add, FloatFormat::X87Extended, 1, 0x1p-64);
	CHECK(r.value == q(1));
	r = run(FloatOperation::Add, FloatFormat::Binary128, 1, 0x1p-64);
	CHECK(r.value != q(1));
	/* a signaling NaN whose payload a narrower format drops stays a NaN */
	common::UInt128 low = (common::UInt128)0x7fff << 112 | 1;
	for (FloatFormat format : {FloatFormat::Binary16, FloatFormat::BFloat16, FloatFormat::Binary32,
				   FloatFormat::Binary64, FloatFormat::X87Extended, FloatFormat::Binary128})
		CHECK(common::softfloat_is_nan(common::float_round(format, low)));
	/* the part of a payload that fits is kept (the NaN by its bits: MSVC's __builtin_nan has no payload) */
	CHECK(common::float_round(FloatFormat::Binary16, q(std::bit_cast<double>(0x7ff923456789abcdull))) ==
	      ((common::UInt128)0x7fff92 << 104));
	/* an integer is rounded once, and one beyond the range is an infinity */
	CHECK(common::float_of_integer(FloatFormat::Binary32, (1LL << 53) + (1LL << 29) + 1, true) ==
	      q(0x1.000002p53));
	CHECK(common::float_of_integer(FloatFormat::Binary16, 65519, true) == q(65504));
	CHECK(common::softfloat_is_infinity(common::float_of_integer(FloatFormat::Binary16, 65520, true)));
	CHECK(common::float_of_integer(FloatFormat::Binary64, -1, false) == q(0x1p128));
	CHECK(!common::float_operate(FloatOperation::Add, FloatFormat::Binary64, FloatRounding::Dynamic, q(1), q(1)).folded);
	CHECK(common::float_compare(common::Comparison::NotEqual, common::softfloat_quiet_nan(), q(1)));
	CHECK(!common::float_compare(common::Comparison::GreaterEqual, common::softfloat_quiet_nan(), q(1)));
	CHECK(common::float_compare(common::Comparison::Equal, q(0.0), q(-0.0)));
}

static void classes(void)
{
	using common::FloatFormat;
	common::UInt128 sign = (common::UInt128)1 << 127, nan = common::softfloat_quiet_nan();
	common::UInt128 signaling = (common::UInt128)0x7fff << 112 | 1;

	CHECK(common::float_class(FloatFormat::Binary64, nan) == common::FloatClassQuietNan);
	CHECK(common::float_class(FloatFormat::Binary64, signaling | sign) == common::FloatClassSignalingNan);
	CHECK(common::float_class(FloatFormat::Binary64, q(-__builtin_inf())) == common::FloatClassNegativeInfinity);
	CHECK(common::float_class(FloatFormat::Binary64, q(-0.0)) == common::FloatClassNegativeZero);
	/* the smallest normal number of each format, and half of it */
	CHECK(common::float_class(FloatFormat::Binary16, q(0x1p-14)) == common::FloatClassPositiveNormal);
	CHECK(common::float_class(FloatFormat::Binary16, q(0x1p-15)) == common::FloatClassPositiveSubnormal);
	CHECK(common::float_class(FloatFormat::BFloat16, q(-0x1p-126)) == common::FloatClassNegativeNormal);
	CHECK(common::float_class(FloatFormat::Binary32, q(-0x1p-127)) == common::FloatClassNegativeSubnormal);
	CHECK(common::float_class(FloatFormat::Binary64, q(0x1p-1022)) == common::FloatClassPositiveNormal);
	CHECK(common::float_class(FloatFormat::Binary64, q(0x1p-1023)) == common::FloatClassPositiveSubnormal);
	CHECK(common::float_class(FloatFormat::X87Extended, q(0x1p-1023)) == common::FloatClassPositiveNormal);
	CHECK(common::float_class(FloatFormat::Binary128, 1) == common::FloatClassPositiveSubnormal);
}

/* decimal parsing at the ends of binary128's range, where the powers of ten
   are thousands of digits */
static common::UInt128 parse(const char *s, int p)
{
	return common::softfloat_parse_with_precision(s, __builtin_strlen(s), p);
}

static common::UInt128 bits(uint64_t high, uint64_t low)
{
	return static_cast<common::UInt128>(high) << 64 | low;
}

static void parsing(void)
{
	CHECK(parse("1.18973149535723176508575932662800702e+4932", 112) == bits(0x7ffeffffffffffff, ~0ull));
	CHECK(parse("3.36210314311209350626267781732175260e-4932", 112) == bits(0x0001000000000000, 0));
	CHECK(parse("6.47517511943802511092443895822764655e-4966", 112) == bits(0, 1));
	CHECK(parse("1e4933", 112) == bits(0x7fff000000000000, 0));
	CHECK(parse("1e-4967", 112) == 0);
	CHECK(parse("123456789012345678901234567890e-29", 52) == q(1.23456789012345678901234567890));
	CHECK(parse("9007199254740993", 52) == q(9007199254740992.0));
	CHECK(parse("9007199254740993.000000000000000000001", 52) == q(9007199254740994.0));
}

int main(void)
{
	parsing();
	integers();
	floats();
	classes();
	host_arithmetic();
	return check_failures;
}
