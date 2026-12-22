/* cxx-run-flags: -std=c++20 -fsema2 */
/* [temp.friend]: friend class and function templates, declared and
   defined, and a class template with friends instantiated */
namespace n
{
class Secret;
template<class T> struct Peeker;
template<class T> int read(const Secret &s, T extra);

class Secret {
    int value = 40;
    template<class T> friend struct Peeker;
    template<class T> friend int read(const Secret &s, T extra);
    template<class T> friend int operator+(const Secret &s, T *) {
        return s.value + static_cast<int>(sizeof(T));
    }
};
template<class T> struct Peeker {
    int peek(const Secret &s) { return s.value; }
};
template<class T> int read(const Secret &s, T extra) {
    return s.value + extra;
}

template<class T> struct Box;
template<class T> int unbox(const Box<T> &b);
template<class T> class Box {
    T held = 7;
    template<class U> friend int unbox(const Box<U> &b);
};
template<class T> int unbox(const Box<T> &b) { return b.held; }
}
int main() {
    n::Secret s;
    n::Peeker<char> p;
    n::Box<int> b;
    char *c = nullptr;
    return p.peek(s) == 40 && n::read(s, 2) == 42 && s + c == 41 &&
                   unbox(b) == 7
               ? 0
               : 1;
}
