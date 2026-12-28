// A template of classes with virtual functions
#pragma once
struct Held {
    virtual int value()
    {
        return 1;
    }
};
template <class T> struct HolderBase {
    virtual int value()
    {
        return sizeof(T);
    }
};
template <class T> struct Holder : HolderBase<T> {
    T of;
};
