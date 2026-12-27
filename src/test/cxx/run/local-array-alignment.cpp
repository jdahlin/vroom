// The x86-64 System V ABI, 3.1.2: a local array of at least 16 bytes is aligned to 16 bytes, whatever its elements.  Skia
// writes 4-byte words to a char[1024] and reads a wrong length back from an odd address.

typedef __UINTPTR_TYPE__ Address;

__attribute__((noinline)) Address misaligned(void *p) {
    return reinterpret_cast<Address>(p) & 15;
}

// (a typedef-name's alignment is not the declaration's own)
typedef long long Eight;
typedef long long AlignedLess[8] __attribute__((aligned(8)));

struct Text {
    char text[3];
};

template <int Odd> __attribute__((noinline)) int arrays() {
    char before[Odd];
    char large[1024];
    char between[Odd];
    char least[16];
    Text objects[7];
    char rows[3][Odd + 5];
    Eight typed[8];
    AlignedLess lower;
    alignas(2) char own[32];
    misaligned(before);
    misaligned(between);
#if defined __x86_64__ && !defined _MSC_VER // (the Microsoft ABI does not have the rule)
    if (misaligned(large) || misaligned(least) || misaligned(objects) || misaligned(rows) ||
        misaligned(typed) || misaligned(lower) || (misaligned(own) & 1))
        return 1;
#else
    misaligned(large);
    misaligned(least);
    misaligned(objects);
    misaligned(rows);
    misaligned(typed);
    misaligned(lower);
    misaligned(own);
#endif
    return 0;
}

int main() {
    return arrays<1>() || arrays<3>() || arrays<5>() || arrays<13>();
}
