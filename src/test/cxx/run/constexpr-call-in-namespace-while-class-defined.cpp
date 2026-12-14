/* A constexpr function template of the class's namespace, called from a
   static_assert while a class of that namespace is being defined, is
   instantiated for the evaluation ([expr.const]/5.3: only members of a
   class being defined are undefined there) */
namespace n {
struct yes { static constexpr bool value = true; };
template<typename T> struct id { using type = T; };
template<typename T, unsigned long = sizeof(T)>
constexpr yes complete(id<T>) { return {}; }
template<typename T> struct W {
    static_assert(complete(id<int>{}).value, "complete");
};
struct Z { W<int> w; };
} // namespace n

int main() { return 0; }
