/* [class.access.spec]/4 is of members: a class first declared by a friend
   declaration is the namespace's, whatever the access around the next one */
struct First {
    friend class Reader;
};
class Second {
    int value = 3;
    friend class Reader &operator>>(class Reader &reader, Second &from);
    friend class Reader;
};
class Reader
{
  public:
    int got = 0;
};
Reader &operator>>(Reader &reader, Second &from)
{
    reader.got = from.value;
    return reader;
}
int main()
{
    Reader reader;
    Second from;
    reader >> from;
    return reader.got - 3;
}
