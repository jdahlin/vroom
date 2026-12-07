// [basic.lookup.argdep]/4: an operator declared after a function that is not
// templated is no candidate in its body, also where the body is analysed
// late (V8's MemoryChunk, whose flag operators follow the class).

#include "temp.dep.candidate-operator-after-ordinary-inline.h"

int main()
{
    n::C c;
    n::D d;
    if (c.young() + n::free_function() != 15)
        return 1;
    if (d.friendly() != 7 || n::default_member() != 99)
        return 2;
    return n::template_signature() == 2 ? 0 : 3;
}
