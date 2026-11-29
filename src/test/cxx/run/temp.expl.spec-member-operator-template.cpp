/* [temp.expl.spec]/1, [temp.names]/1: an explicit specialization of a
   member operator function template, X::operator<< <A> (abseil's
   LogMessage::operator<< <const wchar_t*>). */
struct log_message {
    int n = 0;
    template <typename T> log_message &operator<<(const T &v)
    {
        n += static_cast<int>(v);
        return *this;
    }
};
template <>
log_message &log_message::operator<< <int>(const int &v);
template <> log_message &log_message::operator<< <int>(const int &v)
{
    n += 2 * v;
    return *this;
}
int main()
{
    log_message l;
    l << 3 << 'a';
    return l.n - 103;
}
