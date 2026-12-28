// A member that is kept is emitted by the units that make its class
#pragma once
template <class T> struct Kept {
    __attribute__((used)) int kept()
    {
        return sizeof(T);
    }
    T value;
};
