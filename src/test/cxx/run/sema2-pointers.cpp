/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-units: sema2-pointers-other.cpp */
/* sema2 T15: pointers and references lowered.  42, defined in the other
   unit, passes through a returned pointer, locals, & and **, references
   bound to locals and to calls' lvalues, pointer parameters, pointer
   and reference results (one of the other unit), a const pointer and a
   global's address; a static local pointer is defined; the
   exit status is what arrives.  A null pointer global is defined. */
int *null_global;
int *other_pointer();
int **escape(int **p);
int &other_reference(int *p);
int read(const int *p)
{
    return *p;
}
int *identity(int *p)
{
    return p;
}
int &as_reference(int *p)
{
    return *p;
}
int main()
{
    /* (a pointer to a global, then one to the stack in the next slot,
       both escaped before they are read: if a pointer's slot were
       smaller than a pointer, the second would overwrite part of the
       first) */
    int seed = 0;
    int *start = other_pointer();
    int *next = &seed;
    int **kept = escape(&next);
    int a = **escape(&start);
    int *p = &a;
    int **pp = &p;
    int &r = **pp;
    int &rr = *identity(&r);
    int b = as_reference(&rr);
    const int *c = &b;
    int d = read(c);
    int &e = as_reference(&d);
    int f = e;
    int &h = other_reference(&f);
    int *j = identity(&h);
    static int *k = 0;
    int *const *l = &k;
    int m = *j;
    int **unused = kept;
    const int *n = identity(&m);
    return read(n);
}
