#pragma once
struct Common {
    int value;
};
template <class T> T twice(T value)
{
    return value + value;
}
