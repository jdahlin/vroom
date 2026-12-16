/* [over.built], [temp.constr]: a conversion function template whose
   requires-clause no arithmetic type satisfies (OpenTTD's WindowNumber:
   operator T() for an enum or a class) is no candidate of a built-in operator;
   the int conversion function takes it. */
template <class T> struct IsEnum { static constexpr bool value = __is_enum(T); };
template <class T> struct IsClass { static constexpr bool value = __is_class(T); };
struct Number {
private:
    int value = 0;
public:
    Number() = default;
    Number(int v) : value(v) {}
    operator int() const { return value; }
    template <class T> requires (IsEnum<T>::value || IsClass<T>::value)
    operator T() const { return static_cast<T>(value); }
};
int main()
{
    Number a(3), b(3);
    if (!(a == b))
        return 1;
    if (a + 1 != 4)
        return 2;
    return 0;
}
