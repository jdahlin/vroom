// [ext:gnu_vector_size] an alias-declaration names a GNU vector type
// (fuzztest's coverage.cc: using Vector = uint8_t __attribute__((vector_size(64)))).
typedef unsigned char u8;
using Bytes = u8 __attribute__((vector_size(16)));
using Floats = float __attribute__((vector_size(16)));

static Bytes add(Bytes a, Bytes b) { return a + b; }
static Floats square(Floats a) { return a * a; }

int main()
{
    Bytes v = {1, 2, 3};
    Bytes w = add(v, v);
    Floats f = {1, 2, 3, 4};
    if (w[2] == 6 && static_cast<int>(square(f)[3]) == 16 &&
        sizeof(Bytes) == 16)
        return 0;
    return 1;
}
