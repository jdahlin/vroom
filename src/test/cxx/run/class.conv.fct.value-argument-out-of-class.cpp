// [class.conv.fct]/1, [temp.over.link]/5: conversion functions of a class
// template defined outside it, whose types name a non-type template parameter
// (GLM's qua<T, Q>::operator mat<3, 3, T, Q>)
enum Precision { High, Low };
template <int Columns, class T, Precision P> struct Matrix {
    T value;
};
template <class T, Precision P> struct Quaternion {
    explicit operator Matrix<3, T, P>() const;
    explicit operator Matrix<4, T, P>() const;
    template <class U> operator Matrix<5, U, P>() const;
};
template <class T, Precision P>
Quaternion<T, P>::operator Matrix<3, T, P>() const
{
    return {3};
}
template <class T, Precision P>
Quaternion<T, P>::operator Matrix<4, T, P>() const
{
    return {4};
}
template <class T, Precision P>
template <class U>
Quaternion<T, P>::operator Matrix<5, U, P>() const
{
    return {5};
}

int main()
{
    Quaternion<int, Low> q;
    if (static_cast<Matrix<3, int, Low>>(q).value != 3)
        return 1;
    if (static_cast<Matrix<4, int, Low>>(q).value != 4)
        return 2;
    Matrix<5, char, Low> five = q;
    return five.value - 5;
}
