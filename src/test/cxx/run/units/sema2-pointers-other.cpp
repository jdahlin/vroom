/* the other unit of sema2-pointers.cpp: a pointer and a reference to its
   global */
int forty_two = 42;
int *other_pointer()
{
    return &forty_two;
}
int &other_reference(int *p)
{
    return *p;
}
int **escape(int **p)
{
    return p;
}
