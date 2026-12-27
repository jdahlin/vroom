//% flags -std=c++20
/* [dcl.link]/5: "A C language linkage is ignored in determining the language
   linkage of the names of class members": a member declared in extern "C" and
   defined after it (wuffs, in Skia) */
extern "C" {
struct Status {
    int code;
    inline bool is_ok() const;
    static int count();
};
int plain(int v);
}

inline bool Status::is_ok() const { return code == 0; }
int Status::count() { return 3; }
int plain(int v) { return v + 1; }

struct Later {
    int value() const;
};
extern "C" {
int Later::value() const { return 5; }
}

int main()
{
    Status s{0};
    if (!s.is_ok())
        return 1;
    if (Status::count() != 3 || plain(1) != 2)
        return 2;
    return Later().value() != 5;
}
