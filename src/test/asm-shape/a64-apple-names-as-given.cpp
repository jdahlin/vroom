/* [ext:gnu_asm_labels]: the name of an asm label or #pragma redefine_extname
 * is the object file's, without the underscore Apple's names begin with; and
 * macOS has exp10 as ___exp10 alone.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: vcc_twice: \tbl\tvcc_plain\n
 * MATCH: vcc_twice: \tadrp\tx\d+, vcc_counter@PAGE\n
 * MATCH: __Z7renamedv: \tbl\tnew_name\n
 * MATCH: __Z5powerd: \tbl\t___exp10\n
 * MATCH: __Z5powerf: \tbl\t___exp10f\n
 */
extern "C" int plain() asm("vcc_plain");
extern int counter asm("vcc_counter");
int counter = 3;
int twice(int) asm("vcc_twice");

int twice(int v)
{
    return v + plain() + counter;
}

#pragma redefine_extname old_name new_name
extern "C" int old_name();

int renamed()
{
    return old_name();
}

double power(double x)
{
    return __builtin_exp10(x);
}

float power(float x)
{
    return __builtin_exp10f(x);
}
