/* [abi:mangling.named], [abi:mangle.template-arg]: class templates with
   template template parameter packs in nested specialization arguments */
namespace ts
{
template <typename Next, template <typename> typename... Reducer>
struct next_reducer_is {
    static constexpr bool value = true;
};

template <template <typename> typename... Reducers>
class Assembler {};

template <typename A>
struct StackBottom {};

template <typename Next>
struct Emit {};

template <typename Next>
struct TypeInf {};

const bool *use()
{
    return &next_reducer_is<TypeInf<Emit<StackBottom<Assembler<Emit, TypeInf>>>>,
                            TypeInf, Emit>::value;
}
} // namespace ts
// MANGLE: _ZN2ts3useEv
// MANGLE: _ZN2ts15next_reducer_isINS_7TypeInfINS_4EmitINS_11StackBottomINS_9AssemblerIJS2_S1_EEEEEEEEEJS1_S2_EE5valueE
