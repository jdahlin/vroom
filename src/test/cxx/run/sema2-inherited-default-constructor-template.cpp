/* cxx-run-flags: -std=c++20 -fsema2 */
/* [class.default.ctor]/1: an inherited default constructor that is a
   template's specialization, of a class with a constructor of its own */
struct Base {
    int value;
    template <int V = 7> Base() : value(V)
    {
    }
    Base(int v) : value(v)
    {
    }
};
struct Derived : Base {
    using Base::Base;
    Derived(Derived &&) = default;
};
struct Holder {
    Derived member;
};

int main()
{
    Holder holder;
    Derived alone;
    Derived given(2);
    return holder.member.value + alone.value + given.value - 16;
}
