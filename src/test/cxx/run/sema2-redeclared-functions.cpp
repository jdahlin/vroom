/* a block-scope redeclaration of a function of a deduced return type, and a
   string in braces for an array of unsigned char, to overload resolution */
auto seven() { return 7; }

int length(const unsigned char (&text)[4]) { return text[0]; }

int main()
{
    auto seven();
    if (seven() != 7)
        return 1;
    return length({"abc"}) != 'a';
}
