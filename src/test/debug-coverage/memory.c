// COVER x86_64: n=0 a=85
// (x86_64: 86 before stores of constants took their immediate; the body is three
// instructions shorter, the setup before a has a location the same bytes: a larger share)
// COVER aarch64: n=0 a=66
// (aarch64: 70 before two stores side by side were one stp)
/* An array whose address escapes stays in the frame, visible throughout. */
void use(int *);
int f(int n)
{
    int a[4] = {1, 2, 3, n};
    use(a);
    return a[0] + a[3];
}
