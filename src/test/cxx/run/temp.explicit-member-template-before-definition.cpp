/* [temp.explicit], [temp.point]/7 [impl.clang]: an explicit instantiation
   definition of a member function template before the template's
   definition, which clang instantiates at the end of the unit (abseil's
   LogMessage::CopyToEncodedBufferWithStructuredProtoField). */
struct log_message {
    int n = 0;
    template <int N> void copy(int x);
};
template void log_message::copy<2>(int x);
template <int N> void log_message::copy(int x)
{
    n += N * x;
}
int main()
{
    log_message l;
    l.copy<2>(21);
    return l.n - 42;
}
