/* lib.so: what a library defines, and the program (prog.c) defines too.  The inputs of cases.txt's `dyn` cases
   were made once, in this directory:
     CC="clang --target=x86_64-linux-gnu -fPIC -O1 -ffunction-sections -fdata-sections -fno-ident"
     CC="$CC -fno-asynchronous-unwind-tables -fno-addrsig -w -c"
     for f in lib prog start usedef weakref hiddenref pair ar_def ar_ref ar_pair1 ar_pair2 libref librefweak
        versioned needsver comdat.s; do $CC ...; done
     ld.lld -shared -soname lib.so lib.o -o lib.so                       (libref.so, librefweak.so: the same)
     ld.lld -shared -soname libver.so --version-script=versioned.map versioned.o -o libver.so
     ld.lld -shared -soname needsver.so needsver.o libver.so -o needsver.so
     ar rcD libdef.a ar_def.o; ar rcD libarref.a ar_ref.o; ar rcD libpair.a ar_pair1.o ar_pair2.o */
int f_default(void) { return 1; }
int f_hidden(void) { return 1; }
int f_protected(void) { return 1; }
int f_local(void) { return 1; }
int f_comdat(void) { return 1; }
int f_listed(void) { return 1; }
__attribute__((weak)) int f_weak_here(void) { return 1; }
int f_weak_in_program(void) { return 1; }
int data = 1, bss, common = 1;
int common_larger_here[100];
int f_used(void) { return f_default(); }
