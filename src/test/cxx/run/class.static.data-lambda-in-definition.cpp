/* cxx-run-flags: -std=c++20 -fsema2 */
// [class.static.data]/2, [expr.prim.lambda.closure]/2: a lambda-expression in
// the initializer of a static data member defined outside its class: the
// class's scope, its private members too; one closure type for each
// specialization of a class template (-O0: clang's symbols)
using Function = int (*)(int);
struct Table {
    Function first, second;
};

class Loop
{
  public:
    static Table functions;
    static Function one;
    static int called;
    static Table several[2];
    struct Nested {
        static const Function inner;
    };

  private:
    static int secret;
    static int doubled(int x)
    {
        return 2 * x;
    }
};
int Loop::secret = 5;
Table Loop::functions = {[](int x) -> int { return x + secret; },
                         [](int x) -> int { return doubled(x); }};
Function Loop::one = [](int x) { return x + 1; };
int Loop::called = [] { return secret; }() + [](auto y) { return y; }(3);
Table Loop::several[2] = {{[](int x) { return x; }, nullptr},
                          {nullptr, [](int x) {
                               static int calls = 0;
                               return [=] { return x + ++calls; }();
                           }}};
const Function Loop::Nested::inner = [](int x) { return doubled(x) + 1; };

template <class T> struct Sized {
    static Function size;
    static Table table;
    struct Nested {
        static int made;
    };
};
template <class T>
Function Sized<T>::size = [](int x) -> int { return x + sizeof(T); };
template <class T>
Table Sized<T>::table = {[](int x) -> int { return x * sizeof(T); }, nullptr};
template <class T>
int Sized<T>::Nested::made = [] { return int(sizeof(T)) + 1; }();
template <> Function Sized<char>::size = [](int x) { return -x; };

int main()
{
    if (Loop::functions.first(1) != 6 || Loop::functions.second(4) != 8)
        return 1;
    if (Loop::one(1) != 2 || Loop::called != 8)
        return 2;
    if (Loop::several[0].first(7) != 7 || Loop::several[1].second(7) != 8 ||
        Loop::several[1].second(7) != 9)
        return 3;
    if (Loop::Nested::inner(4) != 9)
        return 4;
    if (Sized<int>::size(1) != 5 || Sized<char>::size(1) != -1 ||
        Sized<short>::table.first(3) != 6 || Sized<int>::Nested::made != 5)
        return 5;
    return 0;
}
