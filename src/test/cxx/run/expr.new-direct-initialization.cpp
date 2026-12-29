// [expr.new]/22, [dcl.init]/17: a parenthesized new-initializer of an object of no class type direct-initializes it:
// by an explicit conversion function too (LLVM's DynamicAPInt through std::uninitialized_copy)
using size = decltype(sizeof 0);
inline void *operator new(size, void *place) noexcept { return place; }

struct Number {
    long value;
    explicit operator long() const { return value; }
};
struct Handle {
    int *held;
    explicit operator int *() const { return held; }
    explicit operator bool() const { return held; }
};
template <class T, class... Args> void construct(T *place, Args &&...args)
{
    ::new (static_cast<void *>(place)) T(static_cast<Args &&>(args)...);
}
template <class T, class From> T made(const From &from)
{
    T *object = new T(from);
    T value = *object;
    delete object;
    return value;
}

int main()
{
    const Number number{42};
    int target = 5;
    Handle handle{&target};
    long placed = 0;
    construct(&placed, number);
    long *plain = new long(number);
    bool *null = new bool(nullptr);
    bool right = placed == 42 && *plain == 42 && !*null && made<long>(number) == 42 && *made<int *>(handle) == 5 &&
                 made<bool>(handle) && made<int>(7L) == 7;
    delete plain;
    delete null;
    return right ? 0 : 1;
}
