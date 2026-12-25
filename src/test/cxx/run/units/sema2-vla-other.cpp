/* the other unit of sema2-vla.cpp: what an array's pointer brings (its
   bytes cannot be written by sema2 yet: no assignment) */
int given(char *p, int n)
{
    return n;
}
int given_int(int *p, int n)
{
    return n;
}
