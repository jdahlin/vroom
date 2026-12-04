/* [abi:mangle.template-arg] [temp.variadic]/5: a non-type template
   parameter's dependent type ("Tn") in a member template of a class
   template's specialization, whose pattern expands the class's bound pack
   I and names the member template's own pack Args only inside an expansion
   of its own: one parameter per element of I, each depending on Args
   (googlemock's WithArgsAction::operator OnceAction<R(Args...)>,
   OnceAction<R(internal::TupleElement<I, std::tuple<Args...>>...)>, a local
   class of it named by libc++'s std::__compatible_with_v in LLVM's
   PassBuilderCallbacksTest.cpp) */
namespace std {
template <bool B, class T = void> struct enable_if {};
template <class T> struct enable_if<true, T> {
    typedef T type;
};
template <class F, class T> struct is_convertible {
    static constexpr bool value = true;
};
template <class... T> struct tuple {};
template <unsigned long I, class T> struct tuple_element {
    typedef int type;
};
} // namespace std
namespace testing {
namespace internal {
template <unsigned long I, class T>
using TupleElement = typename std::tuple_element<I, T>::type;
}
template <class F> struct OnceAction {
    F *f;
};

template <class T> void touch(T &) {}

template <class InnerAction, unsigned long... I> struct WithArgsAction {
    InnerAction inner_action;
    template <typename R, typename... Args,
              typename std::enable_if<
                  std::is_convertible<InnerAction,
                                      OnceAction<R(internal::TupleElement<
                                                   I, std::tuple<Args...>>...)>>::value,
                  int>::type = 0>
    operator OnceAction<R(Args...)>() &&
    {
        struct OA {
            int x;
        };
        OA oa{1};
        touch(oa);
        return OnceAction<R(Args...)>{nullptr};
    }
    /* the class template's pattern alone, not an alias */
    template <typename R, typename... Args,
              typename std::enable_if<
                  std::is_convertible<InnerAction,
                                      OnceAction<R(std::tuple_element<
                                                   I, std::tuple<Args...>>...)>>::value,
                  int>::type = 0>
    int bind(R, Args...)
    {
        return 1;
    }
};
} // namespace testing

struct Inner {};
int use()
{
    testing::WithArgsAction<Inner, 1, 0> w{Inner()};
    testing::OnceAction<int(int, int)> o =
        static_cast<testing::WithArgsAction<Inner, 1, 0> &&>(w);
    (void)o;
    return w.bind(1, 2, 3);
}
// MANGLE: _ZN7testing5touchIZNOS_14WithArgsActionI5InnerJLm1ELm0EEEcvNS_10OnceActionIFT_DpT0_EEEIiJiiETnNSt9enable_ifIXsr3std14is_convertibleIS2_NS4_IFS5_NSt13tuple_elementILm1ESt5tupleIJS7_EEE4typeENSC_ILm0ESE_E4typeEEEEEE5valueEiE4typeELi0EEEvE2OAEEvRS5_
// MANGLE: _ZNO7testing14WithArgsActionI5InnerJLm1ELm0EEEcvNS_10OnceActionIFT_DpT0_EEEIiJiiETnNSt9enable_ifIXsr3std14is_convertibleIS1_NS3_IFS4_NSt13tuple_elementILm1ESt5tupleIJS6_EEE4typeENSB_ILm0ESD_E4typeEEEEEE5valueEiE4typeELi0EEEv
// MANGLE: _ZN7testing14WithArgsActionI5InnerJLm1ELm0EEE4bindIiJiiETnNSt9enable_ifIXsr3std14is_convertibleIS1_NS_10OnceActionIFT_St13tuple_elementILm1ESt5tupleIJDpT0_EEES7_ILm0ESB_EEEEEE5valueEiE4typeELi0EEEiS6_SA_
