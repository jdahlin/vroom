/* cxx-run-requires: cpu=aarch64 */
/*% skip when=opt:0 why=no bits are known there (clang: an error too) */
// [ext:gnu_asm_statements] an "i" operand that is no constant, but each of whose bits is known (clang: from -O1)
extern "C" void abort();
volatile bool flag = true;

int main()
{
    unsigned long r;
    asm("ldr %0, =%1" : "=r"(r) : "i"((((flag ? 1UL << 11 : 0) | 1UL << 54) & (1UL << 54)) >> 51));
    if (r != 8)
        abort();
}
