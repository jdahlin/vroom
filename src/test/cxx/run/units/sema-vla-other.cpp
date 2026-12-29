/* the other unit of sema-vla.cpp: what an array's pointer brings (its
   bytes cannot be written by sema yet: no assignment) */
int given(char *p, int n)
{
    return n;
}
int given_int(int *p, int n)
{
    return n;
}
