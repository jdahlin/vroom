extern int lib_twice(void);
extern int imported(int);
__attribute__((export_name("go"))) int go(void) { return lib_twice() + 1; }
int useimp(int x) { return imported(x); }
void _start(void) { go(); }
