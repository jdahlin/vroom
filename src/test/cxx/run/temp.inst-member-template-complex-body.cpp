/* [temp.inst]/4: a static operator() template's specialization whose body
   has an object of complex type ([ext:gnu_complex]) is made and called. */
_Complex double z;
struct S {
    template <class T> static T operator()(T t)
    {
        _Complex double w = z;
        return t + static_cast<T>(__real__ w);
    }
};
int main()
{
    __real__ z = 1.0;
    return S()(1) - 2;
}
