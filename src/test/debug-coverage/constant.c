// COVER x86_64: k=79
// COVER aarch64: k=45
/* A constant is described as one, whether or not any register holds it. */
void g(int);
void f(void)
{
    int k = 77;
    g(1);
    g(k);
    g(2);
}
