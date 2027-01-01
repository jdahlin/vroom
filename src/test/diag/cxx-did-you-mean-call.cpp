/* a name that is called is corrected to what takes as many arguments, as
   clang does; a qualified one to any */
/* diag-vxx-flags: -std=c++20 -w -ferror-limit=0 */
struct Argument {
};
int first;
void order();
void orders(int);
void order_default(int, int = 1);
template <class T> void convert(T);
struct Class {
    Class(int, int);
};
typedef int Number;
void (*pointer)(int);
struct Callable {
    void operator()(int);
} callable;
namespace n
{
void ordered(int);
}

void calls()
{
    ordere(first);
    ordere();
    ordere(first, first);
    order_defaulted(1);
    order_defaulted(1, (2, 3));
    order_defaulted(1, 2, 3);
    convart(1);
    convart();
    Clazs(1, 2);
    Numbar(1);
    Numbar(1, 2);
    pointar(1);
    pointar();
    callabel(1);
    n::orderef();
}
