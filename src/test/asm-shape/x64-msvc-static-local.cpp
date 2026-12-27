/* [impl.clang], Microsoft's ABI: a local static is guarded by the 4 bytes
 * ?$TSS<n>, its number among the function's static variables, so that objects
 * of clang and cl share it: compared with the thread's _Init_thread_epoch,
 * then _Init_thread_header and _Init_thread_footer around the initialization.
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fno-exceptions
 * MATCH: "?once@@YAHXZ": _Init_thread_epoch(?:.*\n)*?[^\n]*_Init_thread_header(?:.*\n)*?\tcmpl\t\$-1, (?:.*\n)*?[^\n]*"\?make@@YAHXZ"(?:.*\n)*?[^\n]*_Init_thread_footer
 * MATCH: "?once@@YAHXZ": "\?\$TSS1@\?1\?\?once@@YAHXZ@4HA"
 * MATCH: "?once@@YAHXZ": "\?\$TSS2@\?2\?\?once@@YAHXZ@4HA"
 */
int make();

[[gnu::noinline]] inline int once()
{
    static int constant = 5;
    static int first = make();
    {
        static int second = make();
        return constant++ + first + second;
    }
}

int call()
{
    return once();
}
