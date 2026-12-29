/* For Microsoft's target clang does not take an access of one type to leave
 * another alone (-relaxed-aliasing): the int is read again.
 *
 * TARGET: aarch64-pc-windows-msvc
 * LEVEL: -O2
 * MATCH: again: \tldr\tw0, \[x\d+
 */
int again(int *i, float *f)
{
    *i = 1;
    *f = 2;
    return *i;
}
