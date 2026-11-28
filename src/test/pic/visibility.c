/* -fvisibility=: a definition without a visibility attribute or #pragma GCC visibility gets it;
   declarations, statics and explicit visibilities keep theirs (as clang).  bench/vcc-pic.py runs
   this file under each -fvisibility= value with each code model. */
extern int ext;
extern int ext_def;
int ext_def = 1;
int def = 2;
int tent;
static int st;
__attribute__((visibility("default"))) int vdef = 4;
__attribute__((visibility("protected"))) int vprot = 5;
__attribute__((visibility("hidden"))) extern int vhid_ext;
void undef_fn(void);
__attribute__((weak)) void weakfn(void) {}
void f(void) {}
static void sf(void) { st++; }
#pragma GCC visibility push(default)
int pushed_default = 6;
#pragma GCC visibility pop
#pragma GCC visibility push(hidden)
int pushed_hidden = 7;
#pragma GCC visibility pop
__thread int tls = 8;
int use(void)
{
    undef_fn();
    sf();
    weakfn();
    return ext + st + tls + def + tent + vdef + vprot + vhid_ext + ext_def +
           pushed_default + pushed_hidden;
}
