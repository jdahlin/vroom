// [ext:gnu_attributes] aligned on a typedef-name of an array type is the array's alignment, not its elements': the
// size of an element need not be a multiple of it.
typedef int Aligned[3] __attribute__((aligned(16)));
typedef Aligned Same;
typedef int Row __attribute__((aligned(4)));

struct Holder {
    char first;
    Same values;
};

struct Two {
    char first;
    Aligned values[4];
};
static_assert(sizeof(Aligned[4]) == 48 && __builtin_offsetof(Two, values) == 16);

static char before = 1;
static Aligned global = {1, 2, 3};
static_assert(sizeof(Aligned) == 12 && alignof(Aligned) == 16);
static_assert(__builtin_offsetof(Holder, values) == 16 && alignof(Holder) == 16);
static_assert(sizeof(Holder) == 32);

__attribute__((noinline)) int sum(const int *values) {
    if (reinterpret_cast<__UINTPTR_TYPE__>(values) % 16)
        return -1;
    return values[0] + values[1] + values[2];
}

int main() {
    char odd = 2;
    Aligned local = {4, 5, 6};
    Row rows[2] = {7, 8};
    Holder holder = {odd, {1, 1, 1}};
    if (sum(global) != 6 || sum(local) != 15 || sum(holder.values) != 3)
        return 1;
    return rows[1] - 8 + before - 1;
}
