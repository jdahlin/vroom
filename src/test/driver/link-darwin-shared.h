/* what link-darwin-shared.cpp (a dynamic library, and the same source as a bundle) and link-darwin-shared-main.cpp
   say to each other; the inline definitions are in every image, and dyld makes the images use one */
#pragma once

struct Shape {
    virtual ~Shape();
    virtual int area() const = 0;
};

/* thrown by the library, caught by the program: one type_info */
struct Failure {
    int code;
};
template <class T> struct Wrapped {
    T value;
    virtual ~Wrapped() = default;
};

inline int counter()
{
    static int calls;
    return ++calls;
}
inline int shared_variable = 10;

extern int exported_value;
extern thread_local int per_thread;

int library_counter();
int *library_shared_variable();
int *library_per_thread();
int (*library_counter_address())();
void library_throw(int which);
