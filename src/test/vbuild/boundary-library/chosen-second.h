// Declares chosen_size unless an earlier header has, as glibc's headers
// declare pid_t.
#ifndef CHOSEN_SECOND_H
#define CHOSEN_SECOND_H
#ifndef chosen_size_defined
#define chosen_size_defined
typedef unsigned long chosen_size;
#endif
template <typename T> struct Second {
    T value;
    chosen_size size() const { return sizeof(T); }
};
#endif
