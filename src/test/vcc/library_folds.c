/* Calls of the library's functions on constant arrays, and of its minimum and maximum, fold in static data as in clang */
typedef __WCHAR_TYPE__ Wide;
typedef __SIZE_TYPE__ Size;
Size strlen(const char *);
int memcmp(const void *, const void *, Size);
char *strchr(const char *, int);

static const char word[] = "hello", padded[8] = "hi", listed[] = {'a', 'b', 0};
static const char filled[9] = {[0 ... 3] = 'A'};
static const Wide wide[] = L"wide";
static const long long sparse[10] = {[5] = -7, [6] = 8};

static const struct {
	long folded, expected;
} cases[] = {
	{strlen(word + 1), 4},
	{strlen(padded + 3), 0},
	{__builtin_strlen(listed), 2},
	{__builtin_strlen(filled), 4},
	{__builtin_strlen("ab\0cd" + 3), 2},
	{__builtin_wcslen(wide + 1), 3},
	{__builtin_strcmp("a\377", "aa"), 1},
	{__builtin_strncmp("ab", "ac", 1), 0},
	{memcmp("a\0b", "a\0c", 3), -1},
	{__builtin_bcmp("a", "a", 1), 0},
	{__builtin_wcscmp(L"ab", L"ac"), -1},
	{strchr(word, 'l') == word + 2, 1},
	{__builtin_strchr("abc", 'z') == 0, 1},
	{__builtin_memchr("abc", 'b' + 256, 3) != 0, 1},
	{__builtin_wmemchr(wide, L'q', 4) != 0, 0},
	{*word, 'h'},
	{*(sparse + 5), -7},
	{*(sparse + 9), 0},
	{__builtin_fmax(1, 2), 2},
	{__builtin_fminl(4, 3), 3},
	{__builtin_fmax(__builtin_nan(""), 2), 2},
	{__builtin_fmaximum_num(__builtin_nans(""), 2), 2},
	{1 / __builtin_fmax(-0.0, 0.0) > 0, 1},
	{1 / __builtin_fmin(0.0, -0.0) < 0, 1},
};
_Static_assert(__builtin_wcslen(L"abc") == 3, "an integer constant expression");

int main(void)
{
	for (unsigned i = 0; i < sizeof cases / sizeof *cases; i++)
		if (cases[i].folded != cases[i].expected)
			return (int)i + 1;
	return 0;
}
