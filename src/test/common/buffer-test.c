/* Unit test of common/buffer.h: a zero buffer grows from 4096 bytes; a buffer that starts in the caller's bytes (common::buffer_inline) stays there while it fits and moves to the heap, contents kept, when it does not. */
#include <stdlib.h>
#include <string.h>
#include "check.h"
#include "common/buffer.h"

int main(void)
{
	/* a zero buffer: the heap from the first append */
	common::Buffer z = {0};
	CHECK(common::buffer_append(&z, "abc", 3));
	CHECK(z.n == 3 && z.cap == 4096 && !strcmp(z.p, "abc") && !z.flags);
	free(z.p);

	/* inline: empty and terminated before any append */
	char bytes[16];
	common::Buffer b;
	memset(bytes, 'x', sizeof bytes);
	common::buffer_inline(&b, bytes, sizeof bytes);
	CHECK(b.p == bytes && b.n == 0 && b.cap == sizeof bytes && b.p[0] == 0);
	CHECK(b.flags == common::VbufferInline && !b.failed);

	/* 15 bytes and the NUL fit exactly: still the caller's bytes */
	CHECK(common::buffer_append(&b, "0123456789", 10));
	CHECK(common::buffer_append(&b, "abcde", 5));
	CHECK(b.p == bytes && b.n == 15 && (b.flags & common::VbufferInline));
	CHECK(!strcmp(bytes, "0123456789abcde"));

	/* one more: the heap, with what was there, and the flag clear */
	CHECK(common::buffer_append(&b, "f", 1));
	CHECK(b.p != bytes && b.n == 16 && b.cap == 4096 && !(b.flags & common::VbufferInline));
	CHECK(!strcmp(b.p, "0123456789abcdef"));
	CHECK(!strcmp(bytes, "0123456789abcde")); /* the caller's bytes are left alone */

	/* from then on it grows as any heap buffer */
	for (int i = 0; i < 1000; i++)
		CHECK(common::buffer_format_append(&b, "%08d", i));
	CHECK(b.n == 16 + 8000 && b.cap == 8192 && !strncmp(b.p + 16, "00000000" "00000001", 16));
	CHECK(!strcmp(b.p + b.n - 8, "00000999"));
	free(b.p);

	/* one append larger than the caller's bytes and than the first heap size */
	char big[10000];
	memset(big, 'q', sizeof big);
	common::buffer_inline(&b, bytes, sizeof bytes);
	CHECK(common::buffer_append(&b, "ab", 2));
	CHECK(common::buffer_append(&b, big, sizeof big));
	CHECK(b.p != bytes && b.n == 10002 && b.cap == 16384 && !memcmp(b.p, "abqq", 4) && b.p[10001] == 'q' && b.p[10002] == 0);
	free(b.p);

	/* an empty append gives storage and a NUL without leaving the caller's bytes */
	common::buffer_inline(&b, bytes, sizeof bytes);
	CHECK(common::buffer_append(&b, "", 0) && b.p == bytes && b.n == 0 && b.p[0] == 0);

	/* a value's bytes, then zeros up to a multiple */
	common::Buffer v = {};
	uint32_t word = 0x01020304;
	CHECK(common::buffer_value_append<uint32_t>(&v, word) && v.n == 4 && !memcmp(v.p, &word, 4));
	CHECK(common::buffer_align(&v, 4) && v.n == 4);
	CHECK(common::buffer_append(&v, "x", 1) && common::buffer_align(&v, 8) && v.n == 8);
	CHECK(!memcmp(v.p + 4, "x\0\0\0", 5));
	common::buffer_release(&v);
	CHECK(!v.p && !v.n && !v.cap);
	CHECK(common::buffer_align(&v, 16) && v.n == 0);
	common::buffer_release(&v);

	/* releasing one in the caller's bytes leaves them */
	common::buffer_inline(&v, bytes, sizeof bytes);
	common::buffer_append(&v, "hello", 5);
	common::buffer_release(&v);
	CHECK(!v.p && !v.flags && !strcmp(bytes, "hello"));

	/* what a released one does when it cannot grow stays as it was asked for */
	common::Buffer sticky = VBUFFER_STICKY_INIT;
	CHECK(common::buffer_append(&sticky, "x", 1));
	common::buffer_release(&sticky);
	CHECK(!sticky.p && sticky.flags == common::VbufferSticky);

	/* no room for a size that overflows with the NUL's byte, empty or not */
	common::Buffer huge = VBUFFER_STICKY_INIT;
	CHECK(!common::buffer_reserve(&huge, SIZE_MAX) && huge.failed);
	common::Buffer some = VBUFFER_STICKY_INIT;
	CHECK(common::buffer_append(&some, "x", 1));
	CHECK(!common::buffer_reserve(&some, SIZE_MAX - 1) && some.failed && some.n == 1);
	common::buffer_release(&some);
	return check_failures;
}
