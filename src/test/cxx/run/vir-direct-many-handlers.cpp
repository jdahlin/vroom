// [except.handle]/1: the ninth handler of a try block, and the ninth type of
// a dynamic exception specification, are in the exception table too
/* cxx-run-flags: -std=c++14 -Wno-deprecated -fexceptions */
/* cxx-run-vflags: -fvir-cxx=only */
/* cxx-run-symbols-differ: vcc names its LSDA and personality reference
   differently */
#include <stdio.h>
struct A {}; struct B {}; struct C {}; struct D {};
struct E {}; struct F {}; struct G {}; struct H {};

__attribute__((noinline)) void raise(int k)
{
    if (k)
        throw 1.0;
}

int handled(int k)
{
    try {
        raise(k);
    } catch (const A &) { return 1;
    } catch (const B &) { return 2;
    } catch (const C &) { return 3;
    } catch (const D &) { return 4;
    } catch (const E &) { return 5;
    } catch (const F &) { return 6;
    } catch (const G &) { return 7;
    } catch (const H &) { return 8;
    } catch (double) { return 9;
    }
    return 0;
}

void allowed(int k) throw(A, B, C, D, E, F, G, H, double)
{
    raise(k);
}

int main()
{
    printf("%d %d\n", handled(0), handled(1));
    try {
        allowed(1);
    } catch (double) {
        puts("allowed");
    }
}
