/* [ext:gnu_attributes] naked on Windows: the assembly alone, no frame and no unwind data
 * (once "internal error: x86-64: a Windows frame without a frame pointer").
 *
 * TARGET: x86_64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: add: \tleal\t\(%rcx,%rdx\), %eax\n
 * NO-MATCH: add: seh_|%rbp
 */
__attribute__((naked)) int add(int a, int b)
{
    __asm__("leal\t(%rcx,%rdx), %eax\n\tretq");
}
