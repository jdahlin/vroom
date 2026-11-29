/* [temp.friend]/1: a friend declaration naming a specialization by a
   qualified template-id chooses no partial specialization, which here would
   ask what the class being defined derives from (V8's inspector protocol) */
extern "C" int printf(const char *, ...);

template <bool B> struct enable {};
template <> struct enable<true> {
    using type = void;
};
template <typename T> struct up {
    T *pointer;
};

namespace traits
{
struct Base {};
template <typename T, typename = void> struct Traits;
template <typename T>
struct Traits<up<T>, typename enable<__is_base_of(Base, T)>::type> {
    static int read(const T &t)
    {
        return t.secret;
    }
};
} // namespace traits

namespace protocol
{
class Object : public traits::Base {
  public:
    static up<Object> from();
    up<Object> clone() const;

  private:
    int secret = 7;
    friend struct traits::Traits<up<Object>, void>;
};
} // namespace protocol

int main()
{
    protocol::Object o;
    printf("%d\n", traits::Traits<up<protocol::Object>>::read(o));
    return 0;
}
