// [temp.inst]/1: friend Traits<E>; (no class-key), qualified or not, names a
// specialization without instantiating it, so it may be explicitly
// specialized after the class (V8's friend ObjectTraits<ExternalString>).
template <class T> struct Traits { using D = typename T::D; static constexpr int v = 1; };
namespace N { template <class T> struct Q { using D = typename T::D; }; }
class E {
  friend Traits<E>;
  friend N::Q<E>;
  static constexpr int secret = 7;
public:
  using D = int;
};
template <> struct Traits<E> { static constexpr int v = E::secret; };
template <> struct N::Q<E> { static constexpr int v = E::secret + 1; };
int main() { return Traits<E>::v == 7 && N::Q<E>::v == 8 ? 0 : 1; }
