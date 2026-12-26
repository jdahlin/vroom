/* [msvc.throw]: what _CxxThrowException is told of a thrown class: its
 * destructor, its bases and the copy constructor, by the closure ??_O where it
 * has another parameter; of a pointer to const, that (1).  A handler's entry
 * gives the runtime the exception's record, and its end the stack back, which
 * the thrower's frames were on until then.  A noexcept function terminates.
 * _setjmp is told the frame that longjmp unwinds to.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O1
 * FLAGS: -std=c++20 -fexceptions
 * MATCH: "?raise@@YAXXZ": \tleaq\t"_TI2\?AUThrown@@"\(%rip\), %rdx\n(?:.*\n)*?\tcallq\t_CxxThrowException\n
 * MATCH: "?raise_pointer@@YAXPEBUThrown@@@Z": \tleaq\t"_TI3CPEAUThrown@@"\(%rip\), %rdx\n
 * MATCH: "??_OThrown@@QEAAXAEAU0@@Z": \tmovl\t\$71, %r8d\n(?:.*\n)*?\tcallq\t"\?\?0Thrown@@QEAA@AEBU0@H@Z"\n
 * MATCH: "?handle@@YAHXZ": \t\.seh_handler\t__vccxx_handler, @unwind, @except\n
 * MATCH: "?handle@@YAHXZ": \tmovq\t%rsp, (%r\w+)\n(?:.*\n)*?\tcallq\t__vccxx_begin_catch\n(?:.*\n)*?\tcallq\t__vccxx_end_catch\n\taddq\t\$32, %rsp\n\tmovq\t\1, %rsp\n
 * MATCH: "?handle@@YAHXZ": \tcallq\t__vccxx_end_catch_unwinding\n(?:.*\n)*?\tcallq\t"\?\?1Local@@QEAA@XZ"\n(?:.*\n)*?\tcallq\t_Unwind_Resume\n
 * MATCH: "?quiet@@YAXXZ": \tcallq\t__vccxx_terminate\n
 * MATCH: "?jumps@@YAHXZ": \t(?:movq|leaq)\t[^\n]*%rbp[^\n]*, %rdx\n(?:.*\n)*?\tcallq\t_setjmp\n
 * MATCH: "?jumps_past_handlers@@YAHXZ": \t(?:movq|leaq)\t[^\n]*%rbp[^\n]*, %rdx\n(?:.*\n)*?\tcallq\t_setjmpex\n
 */
struct Base {
    int b;
};
struct Thrown : Base {
    Thrown();
    Thrown(const Thrown &, int = 71);
    ~Thrown();
};
struct Local {
    ~Local();
};
void mark(int);
void raise()
{
    throw Thrown();
}
void raise_pointer(const Thrown *p)
{
    throw p;
}
int handle()
{
    Local local;
    try {
        mark(1);
    } catch (const Base &b) {
        return b.b;
    } catch (...) {
        mark(2);
        throw;
    }
    return 0;
}
void quiet() noexcept
{
    mark(3);
}
extern "C" int _setjmp(void *);
extern int buffer[64];
int jumps()
{
    return _setjmp(buffer);
}
extern "C" int _setjmpex(void *);
int jumps_past_handlers()
{
    return _setjmpex(buffer);
}
