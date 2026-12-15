/* data_sections.c with -fPIC: every global through the GOT (the linker builds .got) */
/* vcc-flags: -fPIC */
#include "data_sections.c"
/* vcc-xfail-darwin: T-darwin-vtest, compile: argument to 'section' attribute is not valid for this target: mach-o section specifier req */
