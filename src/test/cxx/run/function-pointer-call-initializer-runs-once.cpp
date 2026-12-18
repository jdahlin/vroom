/* [stmt.dcl]: a const function pointer initialised by a call is read from
   its storage, the call ran once at initialization */
int calls;
int f() { return 0; }
using F = int();
F *get() { ++calls; return f; }
static F *const p = *get();
int main() { p(); return calls != 1; }
