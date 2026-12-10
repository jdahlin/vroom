/* two extern "C" declarations of one function in different namespaces,
   each with its own default argument: a call takes the latest one's
   (clang's behaviour, CWG 1) */
namespace X {
extern "C" int cwg1_f(int a = 1);
}
namespace Y {
extern "C" int cwg1_f(int a = 2) { return a; }
}
using Y::cwg1_f;
int main()
{
    if (cwg1_f() != 2)
        return 1;
    if (cwg1_f(5) != 5)
        return 2;
    return 0;
}
