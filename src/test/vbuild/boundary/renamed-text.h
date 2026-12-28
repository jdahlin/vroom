#pragma once
inline int size_in_text(int x)
{
    if (x)
        return sizeof(long);
    return 0;
}
inline int chosen_in_text()
{
    return chosen(1);
}
