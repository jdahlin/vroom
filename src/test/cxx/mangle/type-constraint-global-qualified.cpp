/* [impl.clang] "Tk": a type-constraint whose concept is named from the global
   namespace (::boost::asio::completion_token_for, boost asio's
   BOOST_ASIO_COMPLETION_TOKEN_FOR). */
namespace outer {
namespace inner {
template <class T, class... S> concept token_for = true;
} // namespace inner
} // namespace outer
template <::outer::inner::token_for<void(int)> T = int>
int f(T = int())
{
    return 0;
}
// MANGLE: _Z1fITkN5outer5inner9token_forIFviEEEiEiT_
int g()
{
    return f();
}
