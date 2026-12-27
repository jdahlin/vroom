/* [over.ics.scs]: a string literal, an argument where one candidate's
   parameter is a pointer to an array: no conversion, not a crash
   (Boost.Contract's overloaded public functions) */
struct Texts {
    int put(char (*)[3])
    {
        return 1;
    }
    int put(const char *text)
    {
        return text[1];
    }
};
int put(const char (*)[3])
{
    return 1;
}
int put(...)
{
    return 2;
}

int main()
{
    Texts texts;
    if (texts.put("ab") != 'b')
        return 1;
    return put("ab") != 2;
}
