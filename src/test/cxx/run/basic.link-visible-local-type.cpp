/* [basic.link]/8 [impl.clang]: a type local to an inline function or template
   is the same type in every translation unit, so a function or variable whose
   type is made of it has an external symbol, used here or not; one of a
   function that is not inline has a local symbol */

inline auto adder()
{
    return [](int n) { return n + 1; };
}
inline auto record()
{
    struct Local {
        int n = 3;
    };
    return Local();
}
template <class T> auto made()
{
    struct Local {
        T n = 4;
    };
    return Local();
}
auto alone()
{
    return [](int n) { return n + 2; };
}

int unused_closure(decltype(adder()) f) { return f(1); }
int unused_local(decltype(record()) r) { return r.n; }
int unused_template(decltype(made<int>()) *r) { return r->n; }
decltype(adder()) returned() { return adder(); }
int used_alone(decltype(alone()) f) { return f(1); }

decltype(adder()) variable = adder();
auto deduced = record();
decltype(made<int>()) object;

struct Friendly {
    friend int befriended(Friendly, decltype(adder()) f) { return f(5); }
};

int main()
{
    if (used_alone(alone()) != 3 || variable(1) != 2)
        return 1;
    if (deduced.n != 3 || object.n != 4)
        return 2;
    if (befriended(Friendly(), adder()) != 6)
        return 3;
    return 0;
}
