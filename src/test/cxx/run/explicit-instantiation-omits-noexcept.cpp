// [temp.explicit]: an explicit instantiation may leave out the exception
// specification of the template's declaration (libstdc++'s extern template of
// has_facet<collate<char>>, declared throw()).
struct Locale {};
template <typename F> bool has_facet(const Locale &) noexcept;
template <typename F> inline bool has_facet(const Locale &) noexcept
{
    return true;
}
struct Facet {};
extern template bool has_facet<Facet>(const Locale &);
template bool has_facet<Facet>(const Locale &);

int main()
{
    return !has_facet<Facet>(Locale{});
}
