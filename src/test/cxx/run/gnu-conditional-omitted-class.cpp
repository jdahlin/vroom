/* [ext:gnu_conditional_omitted]: a first operand of class type, evaluated once
   and converted to bool by a function */
//% flags -std=c++20
int made;
struct Flag {
    int value;
    explicit operator bool() const { return value != 0; }
};
Flag flag(int value)
{
    made++;
    return {value};
}
int main()
{
    Flag first = flag(3) ?: flag(4);
    Flag second = flag(0) ?: flag(5);
    return first.value != 3 || second.value != 5 || made != 3;
}
