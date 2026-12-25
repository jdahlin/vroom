/* Unit test of digest_md5 (common/digest.h): RFC 1321's test suite (A.5) and lengths around the 64-byte block. */
#include <stdio.h>
#include <string.h>
#include "check.h"
#include "common/digest.h"

static int digest_is(const char *text, size_t length, const char *expected)
{
	std::array<uint8_t, 16> digest;
	char hex[33];

	common::digest_md5(text, length, digest);
	for (int i = 0; i < 16; i++)
		snprintf(hex + 2 * i, 3, "%02x", digest[i]);
	return !strcmp(hex, expected);
}

int main(void)
{
	static const struct {
		const char *text;
		const char *digest;
	} suite[] = {
		{"", "d41d8cd98f00b204e9800998ecf8427e"},
		{"a", "0cc175b9c0f1b6a831c399e269772661"},
		{"abc", "900150983cd24fb0d6963f7d28e17f72"},
		{"message digest", "f96b697d7cb7938d525a2f31aaf161d0"},
		{"abcdefghijklmnopqrstuvwxyz", "c3fcd3d76192e4007dfb496cca67e13b"},
		{"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789",
		 "d174ab98d277d9f5a5611c2c9f419d9f"},
		{"12345678901234567890123456789012345678901234567890123456789012345678901234567890",
		 "57edf4a22be3c955ac49da2e2107b67a"},
	};
	for (const auto &one : suite)
		CHECK(digest_is(one.text, strlen(one.text), one.digest));
	char zeros[128];
	memset(zeros, 'x', sizeof zeros);
	CHECK(digest_is(zeros, 55, "04364420e25c512fd958a70738aa8f72"));
	CHECK(digest_is(zeros, 56, "668a72d5ba17f08e62dabcafad6db14b"));
	CHECK(digest_is(zeros, 63, "7dc2ca208106a2f703567bdff99d8981"));
	CHECK(digest_is(zeros, 64, "c1bb4f81d892b2d57947682aeb252456"));
	CHECK(digest_is(zeros, 65, "1bc932052302d074bdec39795fe00cf6"));
	CHECK(digest_is(zeros, 119, "ab347a5f68c8a443cfcddc633f12c24f"));
	CHECK(digest_is(zeros, 120, "fb98667f98096de92620b64f46e1c5b5"));
	CHECK(digest_is(zeros, 128, "d69cb61a6ee87200676eb0d4b90edbcb"));
	return check_failures;
}
