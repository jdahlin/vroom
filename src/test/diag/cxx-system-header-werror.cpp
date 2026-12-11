/* diag-flags: -isystem . -Werror=zero-length-array */
/* [ext.gnu] clang issues no warning or extension diagnostic in a system
   header, also when -Werror=GROUP promotes it to an error, and the
   declaration stays well-formed. */
#include <cxx-system-header-werror.h>
