/* [temp.explicit]/3 [ext:gnu_attributes]: an explicit instantiation
   declaration with an attribute after the class-key and a qualified
   simple-template-id (LLVM's extern template class LLVM_TEMPLATE_ABI
   cfg::Update<BasicBlock *>) */
namespace cfg {
template <class T> struct Update {
    T p;
    T get() const { return p; }
};
}
struct BB {};
extern template class __attribute__((visibility("default"))) cfg::Update<int>;
template class cfg::Update<int>;
int main()
{
    cfg::Update<int> u{3};
    return u.get() - 3;
}
