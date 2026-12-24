// The x86-64 System V ABI, 3.1.2: a local array of at least 16 bytes is aligned to 16 bytes, whatever its elements.  Skia
// writes 4-byte words to a char[1024] and reads a wrong length back from an odd address.

typedef __UINTPTR_TYPE__ Address;

__attribute__((noinline)) Address misaligned(void *p) {
    return reinterpret_cast<Address>(p) & 15;
}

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
    misaligned(before);
    misaligned(between);
#ifdef __x86_64__
    if (misaligned(large) || misaligned(least) || misaligned(objects) || misaligned(rows))
        return 1;
#else
    misaligned(large);
    misaligned(least);
    misaligned(objects);
    misaligned(rows);
#endif
    return 0;
}

int main() {
    return arrays<1>() || arrays<3>() || arrays<5>() || arrays<13>();
}
