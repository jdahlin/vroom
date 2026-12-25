/* cxx-run-flags: -std=c++20 -fsema2 */
/* cxx-run-requires: os!=windows */
/* [expr.prim.this]/2, [temp.deduct]/8: an argument an alias template leaves out of a member's trailing return type is
   checked with the member's object: an unqualified member call there means this-> (HarfBuzz's hb_hash) */
extern "C" int printf (const char *, ...);

template <unsigned P> struct priority : priority<P - 1> {};
template <> struct priority<0> {};
template <typename T, typename> struct head_type { typedef T type; };
template <typename T, typename U> using head = typename head_type<T, U>::type;

struct
{
  private:
  template <typename T> constexpr auto
  impl (const T &v, priority<1>) const -> head<unsigned, decltype (v.hash ())> { return v.hash (); }
  template <typename T> constexpr auto
  impl (const T &v, priority<0>) const -> head<unsigned, decltype ((unsigned) v * 3u)> { return (unsigned) v * 3u; }
  public:
  template <typename T> constexpr auto
  operator () (const T &v) const -> head<unsigned, decltype (impl (v, priority<16> ()))>
  { return impl (v, priority<16> ()); }
}
static const hash;

struct Hashed { constexpr unsigned hash () const { return 7; } };

/* the object's cv-qualifiers count, and a class template's member has one too */
template <class C> struct Overloaded
{
  template <typename T> int change (T) { return 1; }
  template <typename T> auto tried (T v, int) const -> head<int, decltype (change (v))> { return 1; }
  template <typename T> int tried (T, long) const { return 2; }
  template <typename T> auto tried (T v, int) -> head<int, decltype (change (v))> { return 3; }
};

template <class T> concept Hashes = requires (T v) { hash (v); };
struct None {};
static_assert (Hashes<int> && Hashes<Hashed> && !Hashes<None>);
static_assert (hash (5) == 15 && hash (Hashed ()) == 7);

int main ()
{
  Overloaded<char> changed;
  const Overloaded<char> constant;
  printf ("%u %u %d %d\n", hash (4), hash (Hashed ()), changed.tried (1, 0), constant.tried (1, 0));
}
