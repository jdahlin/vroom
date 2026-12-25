/* [ext:gnu_library_builtins] __builtin_debugtrap: a breakpoint execution may
 * resume from, arm64's brk #0xf000, and code after it stays reachable.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __Z4haltv: (.*\n)*?\tbrk\t#0xf000\n
 */
void halt()
{
    __builtin_debugtrap();
}
