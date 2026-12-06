/* [ext:clang_builtin_functions] __builtin_align_up, __builtin_align_down
   and __builtin_is_aligned of a pointer in a constant expression: what the
   variable's alignment tells at the pointer's offset; an alignment above
   it is not constant (clang's rule) */
alignas(32) char buffer[128];
int words[8];

static_assert(__builtin_align_up(&buffer[0], 32) == &buffer[0], "");
static_assert(__builtin_align_up(&buffer[5], 4) == &buffer[8], "");
static_assert(__builtin_align_down(&buffer[7], 4) == &buffer[4], "");
static_assert(__builtin_align_down(&buffer[1], 32) == &buffer[0], "");
static_assert(__builtin_align_up(&buffer[128], 4) == buffer + 128, "");
static_assert(__builtin_is_aligned(&buffer[4], 4), "");
static_assert(!__builtin_is_aligned(&buffer[2], 4), "");
static_assert(__builtin_align_up(&words[1], 4) == &words[1], "");
static_assert(__builtin_is_aligned(&words[2], 4), "");

constexpr char *aligned_up(char *p) { return __builtin_align_up(p, 16); }
char *up = aligned_up(&buffer[3]);

int main()
{
    if (up != &buffer[16] || !__builtin_is_aligned(up, 16))
        return 1;
    if (__builtin_align_down(&buffer[33], 16) != &buffer[32])
        return 2;
    return 0;
}
