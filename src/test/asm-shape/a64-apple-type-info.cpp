/* Apple's arm64: the type_info of a type may be an object in each image, and
 * std::type_info compares the names' text where the top bit of the name's
 * address is set.  An exception of clang's code would not match a handler of
 * ours without it.  A hidden type's and a key function's are one object.
 *
 * TARGET: arm64-apple-macos
 * LEVEL: -O0
 * FLAGS: -std=c++20
 * MATCH: __ZTI6Inline: ^\t\.quad\t.*\n\t\.quad\t__ZTS6Inline-9223372036854775808\n
 * MATCH: __ZTI8TemplateIiE: ^\t\.quad\t.*\n\t\.quad\t__ZTS8TemplateIiE-9223372036854775808\n
 * MATCH: __ZTI6Hidden: ^\t\.quad\t.*\n\t\.quad\t__ZTS6Hidden\n
 * MATCH: __ZTI5Keyed: ^\t\.quad\t.*\n\t\.quad\t__ZTS5Keyed\n
 */
struct Inline {
    virtual ~Inline()
    {
    }
};
template <class T> struct Template {
    virtual ~Template()
    {
    }
};
template struct Template<int>;
struct [[gnu::visibility("hidden")]] Hidden {
    virtual ~Hidden()
    {
    }
};
struct Keyed {
    virtual void key();
};

void Keyed::key()
{
}

void make()
{
    Inline a;
    Hidden b;
}
