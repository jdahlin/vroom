/* [dcl.fct]/22: a call of an abbreviated function template with a function
   parameter pack: its instantiation binds the invented pack. */
int count(auto &&...rest) { return sizeof...(rest); }
int main()
{
    if (count(1, 2, 3) != 3)
        return 1;
    if (count() != 0)
        return 2;
    return 0;
}
