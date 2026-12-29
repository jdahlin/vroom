/* [temp.dep.expr]/3, [temp.res]/4: the type of a generic lambda's parameter
   is dependent, so a statement that begins with a member of a specialization
   named by it is a call, not a declaration, also when nothing the member may
   be is declared yet (WTF's JSONValues.cpp) */
template <typename T> struct Counter;
template <typename T> using CounterOf = Counter<T>;

const auto count = [](auto x) { Counter<decltype(x)>::count(&x); };
const auto add = [](auto &x) { CounterOf<decltype(x)>::count(&x); };

template <> struct Counter<int> {
    static void count(int *) { calls++; }
    static int calls;
};
template <> struct Counter<int &> {
    static void count(int *n) { *n += 1; }
};
int Counter<int>::calls = 0;

int main()
{
    int n = 1;
    count(n);
    add(n);
    if (n != 2)
        return 1;
    return Counter<int>::calls - 1;
}
