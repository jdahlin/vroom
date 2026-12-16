/* [basic.link]/7: a block-scope extern declaration in an inline function of a
   header declares a variable of the namespace, which the unit defines after
   it (OpenTTD's signal_func.h and table/signal_data.h).  The header's inline
   function is analysed where it is used, at the end of the unit, when the
   definition below is declared but is no declaration the function's lookup
   can see. */
#include "block-extern-variable-defined-later.h"
unsigned char use()
{
    return on(B);
}
extern const unsigned char sig[] = { 1, 2 };
int main()
{
    if (use() != 2)
        return 1;
    return 0;
}
