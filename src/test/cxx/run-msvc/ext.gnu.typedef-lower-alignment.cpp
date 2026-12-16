/* [ext:gnu_attributes] aligned below its own alignment on the typedef-name
   of the unnamed class the declaration defines, as <bits/link.h>'s
   La_x86_64_vector: members of that type are placed by the smaller one. */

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
static_assert(sizeof(registers) == 128);
static_assert(__builtin_offsetof(registers, v) == 32);
registers global;
int main()
{
    global.v[1].narrow[3] = 7;
    global.last.narrow[0] = 5;
    const char *base = reinterpret_cast<const char *>(&global);
    int sum = *reinterpret_cast<const int *>(base + 32 + 32 + 12) +
              *reinterpret_cast<const int *>(base + 96);
    return sum - 12;
}
