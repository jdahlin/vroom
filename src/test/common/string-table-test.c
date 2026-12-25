/* Unit test of common/string-table.h: every string is found whole at its offset, equal strings and suffixes share, the
 * order is by the reversed bytes, and many strings (sorted by radix) lie as a few would. */
#include "check.h"
#include "common/string-table.h"

static uint64_t rng = 99;
static uint32_t next(uint32_t n) { rng = rng * 6364136223846793005ull + 1442695040888963407ull; return (uint32_t)(rng >> 33) % n; }

/* a before b, a byte at a time */
static bool before(const common::StringRef &a, const common::StringRef &b)
{
	for (uint32_t i = 0; i < a.n && i < b.n; i++) {
		uint8_t x = a.s[a.n - 1 - i], y = b.s[b.n - 1 - i];
		if (x != y)
			return x > y;
	}
	return a.n > b.n;
}

/* n random strings of few letters, so that suffixes and equal ones are common */
static void random_test(uint32_t n, uint32_t longest, uint32_t letters)
{
	static char text[1 << 18];
	static uint32_t offsets[2000];
	static common::StringRef v[2000];
	static uint8_t table[1 << 18];
	uint32_t used = 0;
	for (uint32_t i = 0; i < n; i++) {
		v[i] = {.s = text + used, .n = next(longest + 1), .out = &offsets[i]};
		for (uint32_t k = 0; k < v[i].n; k++)
			text[used++] = (char)(next(2) ? 'a' : 0xf0 + next(letters));	/* (above 127 too) */
	}
	uint32_t size = common::string_table_layout(v, n, 1);
	CHECK(size <= sizeof table);
	memset(table, 0xee, sizeof table);
	common::string_table_fill(table, v, n, 0);
	uint32_t end = 1;	/* where the next string that shares nothing goes */
	for (uint32_t i = 0; i < n; i++) {
		CHECK(!memcmp(table + *v[i].out, v[i].s, v[i].n) && !table[*v[i].out + v[i].n]);
		CHECK(!i || !before(v[i], v[i - 1]));
		if (*v[i].out == end)
			end += v[i].n + 1;
		else
			CHECK(*v[i].out + v[i].n + 1 == end);
	}
	CHECK(end == size && table[size] == 0xee);
}

int main(void)
{
	uint32_t at[5];
	common::StringRef v[] = {
		{"bar", 3, &at[0]}, {"foobar", 6, &at[1]}, {"foobar", 6, &at[2]}, {"a_longer_foobar", 15, &at[3]}, {"", 0, &at[4]}};
	CHECK(common::string_table_layout(v, 5, 4) == 4 + 16);
	CHECK(at[3] == 4 && at[1] == 4 + 9 && at[2] == at[1] && at[0] == 4 + 12 && at[4] == 4 + 15);
	CHECK(common::string_table_layout(v, 0, 1) == 1);

	for (uint32_t round = 0; round < 40; round++) {
		random_test(1 + next(100), 12, 2);
		random_test(common::string_table_radix_from + next(1500), 1 + next(40), 1 + next(3));
	}
	return check_failures;
}
