// [ext:gnu_vector_size] clang rounds the bytes of a vector up to a power of two
using V = char __attribute__((vector_size(3)));
typedef char W __attribute__((vector_size(6)));
static_assert(sizeof(V) == 4 && alignof(V) == 4);
static_assert(sizeof(W) == 8 && alignof(W) == 8);
int main() { return 0; }
