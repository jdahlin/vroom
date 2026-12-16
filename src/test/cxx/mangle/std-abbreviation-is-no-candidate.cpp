/* [abi:mangling-compression]: So (std::ostream), Si, Sd and Ss abbreviate a
   whole specialization and are no substitution candidates: the reference to
   one is S_, the next type S0_ (libstdc++'s ostream::operator<<(ostream &(*)(ostream &))). */
namespace std {
template <class C> struct char_traits {};
template <class C, class T = char_traits<C>> struct basic_ostream {
    void b(basic_ostream &(*)(basic_ostream &));
    void c(basic_ostream &, basic_ostream &);
};
typedef basic_ostream<char> ostream;
void d(ostream &, ostream &, ostream *);
} // namespace std
void f(std::ostream &o, std::ostream &(*pf)(std::ostream &))
{
    o.b(pf);
    o.c(o, o);
    std::d(o, o, &o);
}
// MANGLE: _ZNSo1bEPFRSoS_E
// MANGLE: _ZNSo1cERSoS_
// MANGLE: _ZSt1dRSoS_PSo
