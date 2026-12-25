/* cxx-run-flags: -std=c++20 -fsema2 */
// [basic.lookup.unqual]/1, [basic.lookup.argdep]: a call in a header's
// function analysed at its use: a function its namespace declares later is no
// candidate, beside function templates argument-dependent lookup finds in the
// arguments' namespace
#include "temp.dep.candidate-later-function-hidden.h"
int main()
{
    Data d{3};
    Holder<Data> h{&d};
    if (core::span(h) != 3 || core::span(Map{4}) != 4)
        return 1;
    return core::size(h) != 53;
}
