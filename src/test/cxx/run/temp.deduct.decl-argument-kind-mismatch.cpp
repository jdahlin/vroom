/* [temp.deduct.decl]/2: of the function templates of the name, one whose
   non-type parameter does not take the type-id written is not matched
   (abseil's LogMessage::operator<< <const wchar_t*> beside
   operator<<(const char (&)[SIZE])). */
struct log_message {
    int n = 0;
    template <int SIZE> log_message &operator<<(const char (&buf)[SIZE])
    {
        n += SIZE;
        return *this;
    }
    template <typename T> log_message &operator<<(const T &v)
    {
        n += *v;
        return *this;
    }
};
template <>
log_message &
log_message::operator<< <const wchar_t *>(const wchar_t *const &v)
{
    n += 2 * *v;
    return *this;
}
int main()
{
    log_message l;
    const wchar_t *w = L"a";
    l << w << "bc";
    return l.n - 197;
}
