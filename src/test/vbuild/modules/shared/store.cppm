module;
#include "common.h"
export module store;
export inline int count = 0;
export template <class T> struct Box {
    T held;
    T get() const { return twice(held); }
};
export Common make(int value) { return {value}; }
int hidden() { return 1; }
