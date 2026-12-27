// missed: ... asked while another template is instantiated
#include "ordered-a.h"
template <typename T, typename = void> struct Known {
    static constexpr int value = 2;
};
template <typename T> struct Known<T, decltype(void(sizeof(T)))> {
    static constexpr int value = 1;
};
template <typename T> int inside()
{
    return Known<T>::value;
}
int called()
{
    return inside<Shape>();
}
