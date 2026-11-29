/* [temp.names]/1, [over.call]: operator-function-id <
   template-argument-list > naming a member function template, called in a
   member of the class (abseil's LogMessage: operator<< <char>(v)), alone
   or beside non-template functions of the name. */
struct log_message {
    int n = 0;
    log_message &operator<<(char v) { return operator<< <char>(v); }
    log_message &twice(char v) { return operator<< <char>(v); }
    template <typename T> log_message &operator<<(const T &v);
};
template <typename T> log_message &log_message::operator<<(const T &v)
{
    n += v;
    return *this;
}
int main()
{
    log_message l;
    l << 'a';
    l.twice('a');
    return l.n - 194;
}
