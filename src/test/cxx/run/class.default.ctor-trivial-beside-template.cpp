// [class.default.ctor]/3: X() = default beside another constructor and a
// constructor template is still trivial (llvm-libc's BigInt).
struct A { int d[2]; };
struct B {
    A val;
    B() = default;
    B(int, int);
    template <class T> B(T v) : val{} { val.d[0] = static_cast<int>(v); }
};
static_assert(__is_trivially_constructible(B));
static_assert(__is_trivially_constructible(B, const B&));
static_assert(__is_trivially_copyable(B));
int main() {
    B b(3L);
    return b.val.d[0] == 3 ? 0 : 1;
}
