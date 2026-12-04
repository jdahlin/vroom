/* [dcl.fct]/22, [expr.prim.lambda.closure]/3: a generic lambda's parameter
   pack of a placeholder type: its instantiation binds the invented pack. */
int main()
{
    auto count = [](auto &&...rest) { return sizeof...(rest); };
    if (count(1, 2, 3) != 3)
        return 1;
    if (count() != 0)
        return 2;
    return 0;
}
