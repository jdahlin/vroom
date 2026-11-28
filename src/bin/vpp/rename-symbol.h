/*
 * rename-symbol.h: vpp --rename-symbol (rename-symbol.cpp)
 */
#ifndef VCC_BIN_VPP_RENAME_SYMBOL_H
#define VCC_BIN_VPP_RENAME_SYMBOL_H

/* the arguments after --rename-symbol; the exit status (the patch on
   stdout, or a reason on stderr) */
int rename_symbol_main(int argc, char **argv);

#endif
