/* [abi:closure-types] a lambda default argument of a member function template defined outside its class, passed to a constructor template (llvm's function_ref): the symbols are clang's, the program runs */
/* cxx-run-flags: -std=c++20 */
namespace std {
template <class T, T v> struct integral_constant { static constexpr T value = v; };
typedef integral_constant<bool, true> true_type;
typedef integral_constant<bool, false> false_type;
template <class T, class U> struct is_same : false_type {};
template <class T> struct is_same<T, T> : true_type {};
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> { typedef T type; };
template <bool B, class T = void> using enable_if_t = typename enable_if<B, T>::type;
template <class T> struct remove_reference { typedef T type; };
template <class T> struct remove_reference<T &> { typedef T type; };
template <class T> struct remove_reference<T &&> { typedef T type; };
template <class T> using remove_reference_t = typename remove_reference<T>::type;
template <class T> struct remove_cv { typedef T type; };
template <class T> struct remove_cv<const T> { typedef T type; };
template <class T> using remove_cv_t = typename remove_cv<T>::type;
}
namespace llvm {
template <typename T> using remove_cvref_t = std::remove_cv_t<std::remove_reference_t<T>>;
template <typename Fn> class function_ref;
template <typename Ret, typename... Params> class function_ref<Ret(Params...)> {
    Ret (*callback)(long callable, Params... params) = nullptr;
    long callable = 0;
    template <typename Callable> static Ret callback_fn(long callable, Params... params)
    {
        return (*reinterpret_cast<Callable *>(callable))(params...);
    }

public:
    template <typename Callable>
    function_ref(Callable &&callable,
                 std::enable_if_t<!std::is_same<remove_cvref_t<Callable>, function_ref>::value> * = nullptr)
        : callback(callback_fn<std::remove_reference_t<Callable>>), callable(reinterpret_cast<long>(&callable))
    {
    }
    Ret operator()(Params... params) const { return callback(callable, params...); }
};
struct Desc { int x; };
struct Model {
    template <typename Info>
    int latency(const Info &i, function_ref<const Desc *(const Desc *)> r = [](const Desc *d) { return d; }) const;
};
template <typename Info>
int Model::latency(const Info &i, function_ref<const Desc *(const Desc *)> r) const
{
    Desc d{i};
    return r(&d)->x;
}
}
int main()
{
    llvm::Model m;
    return m.latency(3) == 3 ? 0 : 1;
}
