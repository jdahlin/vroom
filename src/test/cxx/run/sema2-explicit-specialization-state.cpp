/* cxx-run-flags: -std=c++20 -fsema2 */
/* sema2: [temp.expl.spec]/1: an explicit specialization's definition is its
   own: a recursive call in its body names the specialization being
   defined and instantiates nothing from the template (whose body would be
   ill-formed for int); [temp.explicit]/2: an explicit instantiation
   definition after it changes nothing */
template <class T> int f(T x) { return x.bad(); }
template <> int f(int x)
{
    if (x)
        return f(x - 1) + 2;
    return 1;
}

template <class T> int g(T x) { return x + 1; }
template int g(int);

int main()
{
    int wrong = 0;
    wrong += f(3) != 7;
    wrong += g(4) != 5;
    return wrong;
}
