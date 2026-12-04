/* [abi:mangle.template-arg] [temp.arg.template] a template-argument that
   names an alias template by a qualified name, N::A or C<args>::A, in a
   dependent expression of a return type: the template's
   <template-template-arg> (llvm's hash_value, HashBuilder.h:
   is_detected<hashbuilder_detail::HashCodeHashBuilder::HasAddHashT, T>) */
namespace std {
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T> T &declval();
template <class...> using void_t = void;
template <class T, T v> struct integral_constant { static constexpr T value = v; };
using true_type = integral_constant<bool, true>;
using false_type = integral_constant<bool, false>;
}
namespace llvm {
namespace detail {
template <class, template <class...> class Op, class... Args> struct detector { using value_t = std::false_type; };
template <template <class...> class Op, class... Args>
struct detector<std::void_t<Op<Args...>>, Op, Args...> { using value_t = std::true_type; };
}
template <template <class...> class Op, class... Args>
using is_detected = typename detail::detector<void, Op, Args...>::value_t;
struct hash_code { unsigned v; };
template <class H, int E> class HashBuilder {
public:
    template <class T> using HasAddHashT = decltype(addHash(std::declval<HashBuilder &>(), std::declval<T &>()));
    void add(int) {}
};
class Hasher { public: unsigned Code = 0; };
namespace hashbuilder_detail {
using HashCodeHashBuilder = HashBuilder<Hasher, 1>;
}
struct Foo { int x; };
template <class T> using Top = decltype(addHash(std::declval<T &>()));
namespace hashbuilder_detail { template <class T> using Ns = decltype(addHash(std::declval<T &>())); }

template <class H> void addHash(H &, const Foo &) {}
void addHash(Foo &) {}
template <typename T>
std::enable_if_t<is_detected<hashbuilder_detail::HashCodeHashBuilder::HasAddHashT, T>::value, hash_code>
hash_value(const T &Value)
{
    return hash_code{1};
}
template <typename T>
std::enable_if_t<is_detected<hashbuilder_detail::Ns, T>::value, hash_code> hash_ns(const T &Value)
{
    return hash_code{2};
}
template <typename T>
std::enable_if_t<is_detected<HashBuilder<Hasher, 1>::HasAddHashT, T>::value, hash_code> hash_member(const T &Value)
{
    return hash_code{3};
}
template <typename T>
std::enable_if_t<!is_detected<hashbuilder_detail::Ns, T>::value, hash_code> hash_ns(const T &Value)
{
    return hash_code{4};
}
}
int use()
{
    llvm::Foo f{1};
    return llvm::hash_value(f).v + llvm::hash_ns(f).v + llvm::hash_member(f).v + llvm::hash_ns(5).v;
}
// MANGLE: _ZN4llvm10hash_valueINS_3FooEEENSt9enable_ifIXsr11is_detectedINS_11HashBuilderINS_6HasherELi1EE11HasAddHashTET_EE5valueENS_9hash_codeEE4typeERKS7_
// MANGLE: _ZN4llvm11hash_memberINS_3FooEEENSt9enable_ifIXsr11is_detectedINS_11HashBuilderINS_6HasherELi1EE11HasAddHashTET_EE5valueENS_9hash_codeEE4typeERKS7_
// MANGLE: _ZN4llvm7hash_nsIiEENSt9enable_ifIXntsr11is_detectedINS_18hashbuilder_detail2NsET_EE5valueENS_9hash_codeEE4typeERKS4_
// MANGLE: _ZN4llvm7hash_nsINS_3FooEEENSt9enable_ifIXsr11is_detectedINS_18hashbuilder_detail2NsET_EE5valueENS_9hash_codeEE4typeERKS5_
