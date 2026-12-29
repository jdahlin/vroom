/* A function with landing pads names the run-time library's handler, whose data
 * is the call-site table.  A pad runs below what threw: it finds the frame from
 * x29 and makes room for the stack arguments of its calls (mark's ninth), and
 * the handler's end gives the stack back.  _setjmp is told the stack pointer at
 * the entry, the frame that longjmp unwinds to: above the frame record, and
 * above the 64 bytes of registers that va_start makes a function store.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fexceptions
 * MATCH: "?handle@@YAHXZ": \t\.seh_handler\t__vccxx_handler, @unwind, @except\n
 * MATCH: "?handle@@YAHXZ": \tsub\tsp, sp, #16\n(?:.*\n)*?\tbl\t__vccxx_begin_catch\n(?:.*\n)*?\tbl\t__vccxx_end_catch\n\tmov\tsp, x\d+\n
 * MATCH: "?handle@@YAHXZ": \t\.seh_handlerdata\n\t\.long\t\.Lvcclsda\d+@IMGREL\n
 * MATCH: "?jumps@@YAHXZ": \tadd\tx1, x29, #16\n(?:.*\n)*?\tbl\t_setjmpex\n
 * MATCH: "?jumps_variadic@@YAHHZZ": \tadd\tx1, x29, #80\n(?:.*\n)*?\tbl\t_setjmpex\n
 */
void mark(int, int, int, int, int, int, int, int, int);
int handle()
{
    try {
        mark(1, 2, 3, 4, 5, 6, 7, 8, 9);
    } catch (int e) {
        mark(1, 2, 3, 4, 5, 6, 7, 8, e);
        return 1;
    }
    return 0;
}
extern "C" int _setjmp(void *);
extern int buffer[128];
int jumps()
{
    return _setjmp(buffer);
}
int jumps_variadic(int n, ...)
{
    __builtin_va_list ap;
    __builtin_va_start(ap, n);
    n = __builtin_va_arg(ap, int);
    __builtin_va_end(ap);
    return _setjmp(buffer) + n;
}
