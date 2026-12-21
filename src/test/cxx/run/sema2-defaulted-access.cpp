/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: a defaulted constructor or assignment operator, chosen by
   overload resolution and allowed by access, does what the implicit one
   does ([dcl.fct.def.default]/5, [class.copy.assign]/12) */
struct Made {
    int value;
    static Made make()
    {
        Made m;
        m.value = 5;
        return m;
    }

  private:
    Made() = default;
};
struct Assigned {
    int a, b;
    Assigned &operator=(const Assigned &) = default;
};
struct NonConst {
    int a;
    NonConst &operator=(NonConst &) = default;
};
int main()
{
    if (Made::make().value != 5)
        return 1;
    Assigned p{1, 2}, q{3, 4};
    p = q;
    if (p.a != 3 || p.b != 4)
        return 2;
    NonConst n{1}, m{9};
    n = m;
    if (n.a != 9)
        return 3;
    return 0;
}
