// shared: the members are emitted in the order this unit declares the
// classes (Drawn, Sheet, Pen, Ink), not in that of the file
#include "ordered-a.h"
#include "ordered-b.h"
int Ink::colour() const
{
    return 1;
}
int Pen::width() const
{
    return 2;
}
int Sheet::size() const
{
    return 3;
}
int Drawn::lines() const
{
    return 4;
}
