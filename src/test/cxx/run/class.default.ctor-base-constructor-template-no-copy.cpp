// [class.default.ctor]/1, /2: a base whose only constructor is a template
// taking a required parameter (and whose implicit copy constructor is
// deleted, so no entity) has no default constructor: a defaulted X() in the
// derived template is deleted, not ill-formed (LLVM's raw_ostream_proxy.h).
struct Stream {
  Stream(const Stream &) = delete;
  explicit Stream(bool unbuffered = false) : value(unbuffered) {}
  bool value;
};

template <class T = Stream> class Adaptor : public T {
protected:
  template <class... A>
  explicit Adaptor(Stream &o, A &&...a) : T(a...), proxied(&o) {}
  Stream *proxied;
};

template <class T = Stream> class Pw : public Adaptor<T> {
protected:
  Pw() = default;
  template <class... A>
  explicit Pw(Stream &o, A &&...a) : Adaptor<T>(o, a...) {}
};

class Final : public Pw<> {
public:
  Final(Stream &o) : Pw<>(o) {}
  Stream *target() const { return proxied; }
};

int main()
{
    static_assert(!__is_constructible(Adaptor<>), "no default constructor");
    Stream s;
    Final f(s);
    if (f.target() != &s)
        return 1;
    return 0;
}
