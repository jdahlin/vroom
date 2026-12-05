/* [dcl.fct.def.general]/2: a class template specialization passed by value
   to a function definition that never names it otherwise is still
   instantiated there: the calling convention needs its layout (passed in
   registers on x86-64 and arm64), so the parameters after it are where the
   caller put them */
#ifndef SHARED_H
#define SHARED_H

template <typename T> struct Ref {
    const T *data;
    unsigned long size;
};

struct Info {
    const void *a, *b, *c;
};

struct Consumer {
    virtual int occurrence(const void *decl, unsigned roles, Ref<int>,
                           unsigned location, Info) = 0;
};

int unnamed_parameter(Ref<long>, int after);
int named_unused(Ref<short> r, int after);
int through_virtual(Consumer &c);
Consumer &make_consumer();

#endif
