//% skip when=os:emscripten why=inline assembly of x86-64 and arm64
//% skip when=os:darwin why=its assembler names lack Mach-O's underscore
// [dcl.asm]: asm-declarations at namespace scope, in a namespace and in a
// linkage specification, are assembled with the translation unit.
#if defined(__x86_64__)
#define LOAD(n) " movl $" #n ", %eax\n ret\n"
#else
#define LOAD(n) " mov w0, #" #n "\n ret\n"
#endif

asm(".text\n"
    ".globl seven\n"
    "seven:\n" LOAD(7));

namespace n {
asm(".text\n"
    ".globl eight\n"
    "eight:\n" LOAD(8));
}

extern "C" {
asm(".text\n"
    ".globl nine\n"
    "nine:\n" LOAD(9));
}

extern "C" int seven();
extern "C" int eight();
extern "C" int nine();

int main()
{
    return seven() == 7 && eight() == 8 && nine() == 9 ? 0 : 1;
}
