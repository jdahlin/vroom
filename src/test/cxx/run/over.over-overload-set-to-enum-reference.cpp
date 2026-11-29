/* [over.over]/1: an overload set (a manipulator template, as std::endl) has
   no conversion to a reference to an enumeration or arithmetic type, so
   such a candidate is not viable, not unknown (V8's std::cout << std::endl
   beside operator<<(std::ostream&, const SomeEnum&)) */
enum class Mode { a };
enum Plain { b };

struct Stream {
    int count = 0;
    Stream &operator<<(Stream &(*f)(Stream &)) { return f(*this); }
};

template <class T> T &end(T &s)
{
    s.count += 10;
    return s;
}

Stream &operator<<(Stream &s, const Mode &) { s.count += 1; return s; }
Stream &operator<<(Stream &s, const Plain &) { s.count += 2; return s; }
Stream &operator<<(Stream &s, const int &) { s.count += 4; return s; }

int main()
{
    Stream s;
    s << end;
    s << Mode::a << b << 3 << end;
    if (s.count != 27)
        return 1;
    return 0;
}
