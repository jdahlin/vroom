/* the other unit of sema2-const-constants.cpp: x's definition is there,
   with external linkage */
extern const int x;
extern int global;
const int *address_of_x()
{
    return &x;
}
int read_global()
{
    return global;
}
