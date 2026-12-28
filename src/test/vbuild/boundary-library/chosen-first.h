// A library's header (found by -I, outside the directory of the sources):
// vbuild puts it in the file it chooses for the group.
#ifndef CHOSEN_FIRST_H
#define CHOSEN_FIRST_H
#ifndef chosen_size_defined
#define chosen_size_defined
typedef unsigned long chosen_size;
#endif
inline chosen_size first_size(chosen_size n)
{
    return n + 1;
}
#endif
