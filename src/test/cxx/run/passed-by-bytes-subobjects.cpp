/* cxx-run-requires: os!=windows */
/* (trivial_abi for Microsoft's ABI is refused) */
/* [abi:calls]: a class passed by its bytes is passed as its bases and members are, also those that declare an assignment
   operator, or ask for trivial_abi, and that nothing else asked about */
template <class T> class TimeBase {
  public:
    T &operator=(T other)
    {
        us = other.us;
        return *static_cast<T *>(this);
    }
    T operator+(long d) const { return T(us + d); }
    long value() const { return us; }

  protected:
    constexpr explicit TimeBase(long us) : us(us) {}
    long us;
};
class Time final : public TimeBase<Time> {
  public:
    static Time now() { return Time(40); }

  private:
    friend class TimeBase<Time>;
    explicit constexpr Time(long us) : TimeBase(us) {}
};
struct Assigned {
    int a;
    Assigned &operator=(Assigned);
};
struct Derived : Assigned {
    int b;
};
struct [[clang::trivial_abi]] Asked {
    int a;
};
struct Holder {
    Asked held[2];
};
union Either {
    Derived derived;
    int i[2];
};
__attribute__((noinline)) long value(Time t)
{
    return t.value();
}
__attribute__((noinline)) int sum(Derived d, Holder h, Either e)
{
    return d.a + d.b * 10 + h.held[0].a * 100 + h.held[1].a * 1000 + e.i[1] * 10000;
}
__attribute__((noinline)) Derived make(int a, int b)
{
    return {{a}, b};
}
int main()
{
    Derived d = make(1, 2);
    if (value(Time::now() + 2) != 42)
        return 1;
    return sum(d, {{{3}, {4}}}, {d}) != 24321;
}
