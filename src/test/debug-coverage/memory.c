// COVER x86_64: n=0 a=86
// COVER aarch64: n=0 a=70
/* An array whose address escapes stays in the frame, visible throughout. */
void use(int *);
int f(int n)
{
    int a[4] = {1, 2, 3, n};
    use(a);
    return a[0] + a[3];
}
