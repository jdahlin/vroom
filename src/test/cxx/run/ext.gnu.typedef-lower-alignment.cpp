/* [ext:gnu_attributes] aligned below its own alignment on the typedef-name
   of the unnamed class the declaration defines, as <bits/link.h>'s
   La_x86_64_vector: members of that type are placed by the smaller one. */
/* the class layout of the two ABIs: Itanium's value, the Microsoft one's */
#ifdef _WIN32
#define ABI(itanium, microsoft) microsoft
#else
#define ABI(itanium, microsoft) itanium
#endif

typedef union {
    __attribute__((aligned(32))) float wide[8];
    int narrow[4];
} vector_registers __attribute__((aligned(8)));
struct registers {
    long first;
    vector_registers v[2];
    vector_registers last;
};
static_assert(alignof(vector_registers) == 8);
static_assert(sizeof(vector_registers) == 32);
static_assert(sizeof(registers) == ABI(104, 128));
static_assert(__builtin_offsetof(registers, v) == ABI(8, 32));
registers global;
int main()
{
    global.v[1].narrow[3] = 7;
    global.last.narrow[0] = 5;
    const char *base = reinterpret_cast<const char *>(&global);
    int sum = *reinterpret_cast<const int *>(base + 8 + 32 + 12) +
              *reinterpret_cast<const int *>(base + 72);
    return sum - 12;
}
