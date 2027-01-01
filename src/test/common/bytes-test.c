/* Unit test of common/bytes.h: both byte orders at odd addresses, alignment including 0. */
#include "check.h"
#include "common/bytes.h"

int main(void)
{
	uint8_t b[16] = { 0 };

	common::vbytes_store_u16(b + 1, 0x1234);
	CHECK(b[1] == 0x34 && b[2] == 0x12 && common::vbytes_load_u16(b + 1) == 0x1234);
	common::vbytes_store_u32(b + 3, 0x01020304);
	CHECK(b[3] == 4 && b[6] == 1 && common::vbytes_load_u32(b + 3) == 0x01020304);
	common::vbytes_store_u64(b + 7, 0x0102030405060708ull);
	CHECK(b[7] == 8 && b[14] == 1 && common::vbytes_load_u64(b + 7) == 0x0102030405060708ull);
	common::vbytes_store_u16_be(b + 1, 0x1234);
	CHECK(b[1] == 0x12 && b[2] == 0x34 && common::vbytes_load_u16_be(b + 1) == 0x1234);
	common::vbytes_store_u32_be(b + 3, 0x01020304);
	CHECK(b[3] == 1 && b[6] == 4 && common::vbytes_load_u32_be(b + 3) == 0x01020304);
	common::vbytes_store_u64_be(b + 7, 0x0102030405060708ull);
	CHECK(b[7] == 1 && b[14] == 8 && common::vbytes_load_u64_be(b + 7) == 0x0102030405060708ull);
	static const uint8_t big_endian_bytes[] = { 0xde, 0xad, 0xbe, 0xef };
	static const uint8_t little_endian_bytes[] = { 0xef, 0xbe, 0xad, 0xde };
	CHECK(common::vbytes_load_u32_be(big_endian_bytes) == 0xdeadbeef);
	CHECK(common::vbytes_load_u32(little_endian_bytes) == 0xdeadbeef);

	CHECK(common::valign_up(0, 8) == 0 && common::valign_up(1, 8) == 8 && common::valign_up(8, 8) == 8 && common::valign_up(9, 8) == 16);
	CHECK(common::valign_up(10, 0) == 10 && common::valign_up(10, 1) == 10);
	CHECK(common::valign_up(10, 6) == 12);	/* not a power of two */
	CHECK(common::valign_up(~(uint64_t)0 - 15, 16) == ~(uint64_t)0 - 15);
	CHECK(common::valign_skew(5, 0, 7) == 5 && common::valign_skew(5, 1, 7) == 5);
	CHECK(common::valign_skew(0x1000, 0x1000, 0x234) == 0x1234);
	CHECK(common::valign_skew(0x1234, 0x1000, 0x234) == 0x1234);
	CHECK(common::valign_skew(0x1235, 0x1000, 0x234) == 0x2234);
	CHECK(common::valign_skew(0x1235, 0x1000, 0x1234) == 0x2234);	/* skew is taken modulo a */
	CHECK(common::align_up_power(0u, 8) == 0 && common::align_up_power(9u, 8) == 16 && common::align_up_power(-9, 8) == -8);
	CHECK(common::align_up_power(~(uint64_t)0 - 15, 16) == ~(uint64_t)0 - 15);

	uint8_t stored[18];
	memset(stored, 0xee, sizeof stored);
	common::bytes_store(stored, (uint64_t)0x1122334455667788, 3);
	CHECK(stored[0] == 0x88 && stored[1] == 0x77 && stored[2] == 0x66 && stored[3] == 0xee);
	common::bytes_store(stored, (uint64_t)0x8000000000000001, 16);	/* zeros past the value */
	CHECK(common::vbytes_load_u64(stored) == 0x8000000000000001 && common::vbytes_load_u64(stored + 8) == 0 && stored[16] == 0xee);
#ifdef __SIZEOF_INT128__
	common::bytes_store(stored, (unsigned __int128)7 << 64 | 9, 16);
	CHECK(common::vbytes_load_u64(stored) == 9 && common::vbytes_load_u64(stored + 8) == 7);
#endif
	return check_failures;
}
