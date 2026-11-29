// [temp.explicit], [temp.arg.explicit]/4: explicit instantiation of a member
// template whose trailing pack is deduced from the declared type.
struct hint { int v; };
struct root {
  int n = 0;
  template <int F = 0, class... H> void fr(void *p, H... h);
};
template <int F, class... H> void root::fr(void *, H...) { n += F + int(sizeof...(H)) + 1; }
template void root::fr<0>(void *);
template void root::fr<1>(void *);
template void root::fr<0>(void *, hint);
template void root::fr<2>(void *, hint, int);
int main()
{
    root r;
    r.fr<1>(nullptr);
    r.fr<0>(nullptr, hint{});
    r.fr<2>(nullptr, hint{}, 1);
    return r.n - 9;
}
