// A deduction guide whose template-id expands a dependent pack into the
// parameters before the template's own pack ([temp.variadic]/7): libstdc++'s
// cartesian_product_view(_Vs&&...) -> cartesian_product_view<all_t<_Vs>...>.
template<class T> using all_t = T;
template<class T> concept Viewish = true;

template<class First, class... Vs>
    requires (Viewish<First> && ... && Viewish<Vs>)
struct View {
    int count = 1 + sizeof...(Vs);
};

template<class... Vs>
View(Vs&&...) -> View<all_t<Vs>...>;

int main()
{
    View<int, char> v;
    return v.count != 2;
}
