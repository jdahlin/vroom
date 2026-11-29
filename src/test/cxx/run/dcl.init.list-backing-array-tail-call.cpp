// [dcl.init.list]/5: a std::initializer_list's backing array in the frame of
// a function returning a call that reads it: no sibling call (the callee
// would read a dead frame).
extern "C" int printf(const char *, ...);
namespace std
{ // as libc++'s: the compiler fills in the pointer and the length
template <class E> class initializer_list
{
    const E *begin_;
    decltype(sizeof 0) size_;

  public:
    constexpr initializer_list() noexcept : begin_(nullptr), size_(0) {}
    constexpr const E *begin() const noexcept { return begin_; }
    constexpr const E *end() const noexcept { return begin_ + size_; }
};
} // namespace std

__attribute__((noinline)) int digits(std::initializer_list<int> l)
{
    volatile int scratch[32];
    for (int i = 0; i < 32; i++)
        scratch[i] = -1;
    int s = 0;
    for (int v : l)
        s = s * 10 + v;
    return s;
}
int three() { return digits({1, 2, 3}); }
int two(int a) { return digits({a, a + 1}); }

int main()
{
    printf("%d %d\n", three(), two(4));
}
