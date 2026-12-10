/* [temp.explicit]/5: an explicit instantiation definition of a member
   variable template that is not defined; [class.static.data]/4: an
   in-class initializer and another on the definition */
/* diag-differs: clang words it "explicit instantiation of undefined variable template", "already has an initializer" */
class C {
    template <typename T> static const T right_inst = T(10);
    template <typename T> static const T twice = T(1);
};
template const int C::right_inst<int>;
template <typename T> const T C::twice = T(1);
