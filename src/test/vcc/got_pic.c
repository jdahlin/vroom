/* data_sections.c with -fPIC: every global through the GOT (the linker builds .got) */
/* vcc-flags: -fPIC */
#include "data_sections.c"
/*% skip when=os:darwin why=ELF section names (Mach-O's are SEGMENT,SECTION) */
