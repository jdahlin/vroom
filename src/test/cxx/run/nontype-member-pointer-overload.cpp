/* [over.over]/1, [temp.arg.nontype]: an overloaded member function name as a
   pointer-to-member non-type template argument selects the overload matching
   the parameter's type. */

struct Emitter {
    int last = 0;

    void op(int a) { last = a + 10; }
    void op(int a, int b) { last = a * 10 + b; }
    void vop(double a) { last = static_cast<int>(a); }
    void vop(int a, int b, int c) { last = a * 100 + b * 10 + c; }
};

template <typename Dst, typename Arg, typename... Args>
struct Helper {
    Emitter *e;
    bool use_v;

    template <void (Emitter::*vfn)(Dst, Dst, Arg, Args...),
              void (Emitter::*fn)(Dst, Arg, Args...)>
    void emit(Dst dst, Arg arg, Args... args)
    {
        if (use_v)
            (e->*vfn)(dst, dst, arg, args...);
        else
            (e->*fn)(dst, arg, args...);
    }

    template <void (Emitter::*vfn)(Dst, Arg, Args...),
              void (Emitter::*fn)(Dst, Arg, Args...)>
    void emit(Dst dst, Arg arg, Args... args)
    {
        if (use_v)
            (e->*vfn)(dst, arg, args...);
        else
            (e->*fn)(dst, arg, args...);
    }
};

template <typename Dst, typename Arg, typename... Args>
void call_op(Emitter *e, bool use_v, Dst dst, Arg arg, Args... args)
{
    Helper<Dst, Arg, Args...>{e, use_v}.template emit<&Emitter::vop,
                                                      &Emitter::op>(dst, arg,
                                                                    args...);
}

int main()
{
    Emitter e;
    call_op(&e, false, 3, 4);
    if (e.last != 34)
        return 1;
    call_op(&e, true, 3, 4);
    if (e.last != 334)
        return 2;
    return 0;
}
