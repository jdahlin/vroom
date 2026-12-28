// ... which it does by an alias template, for any type
#pragma once
#include "altered-hidden.h"
struct NamesHidden {
    template <class T> using Named = typename T::Hidden;
};
template <class T> NamesHidden::Named<T> *hidden_of(T *);
