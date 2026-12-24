/* diag-vxx-flags: -std=c++20 -fsema2 --target=x86_64-linux-gnu */
/* sema2: the class a pointer to member names is not instantiated there, but where a conversion asks for its bases; with Microsoft's layout, naming it does instantiate it ([dcl.mptr], [temp.inst]/2) */
template <class T> struct Bad {
    typename T::none y;
    int m;
};
struct B {
    int b;
};
int Bad<int>::*named;
void parameter(int (Bad<char>::*)(long));
using Named = long Bad<long>::*;
int Bad<short>::*converted = &B::b;
