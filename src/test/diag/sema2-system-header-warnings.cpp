/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: clang issues no warning, nor its notes, in a system header, also
   for a template of one instantiated here; diagnose_if's it does
   (ShowInSystemHeader).  The same code here is warned of. */
#include "sema2-system-header-warnings.h"
char8_t low = Limits<char8_t>::low();
char16_t top = Limits<char16_t>::top;
unsigned char narrow = 300;
Pair mine() { return Pair{.a = 1, .a = 2}; }
void here() { told(); }
