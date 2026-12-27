//% flags -std=c++20
/* #pragma GCC visibility, #pragma weak and #pragma redefine_extname in C++:
   malformed, and applied to what cannot have them */
#pragma GCC visibility
#pragma GCC visibility hidden
#pragma GCC visibility push
#pragma GCC visibility push(
#pragma GCC visibility push(hidden
#pragma GCC visibility push(nothing)
#pragma GCC visibility push(hidden) more
#pragma GCC visibility pop
#pragma GCC visibility pop
#pragma weak
#pragma weak 3
#pragma weak a b
#pragma weak a =
#pragma weak never
#pragma redefine_extname
#pragma redefine_extname one
#pragma redefine_extname in_cxx other
void in_cxx();
static void local();
#pragma weak local
static void local() {}
extern "C" void named() __asm__("assembler_name");
#pragma redefine_extname named again
void use()
{
    local();
    in_cxx();
    named();
}
