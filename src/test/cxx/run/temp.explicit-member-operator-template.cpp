/* [temp.explicit]/2: explicit instantiations of a member operator function
   template's specializations, named without template arguments. */
namespace n {
struct log_message {
    int c = 0;
    log_message &operator<<(char v);
    template <typename T> log_message &operator<<(const T &v);
};
template <typename T> log_message &log_message::operator<<(const T &v)
{
    c += v;
    return *this;
}
extern template log_message &log_message::operator<<(const char &v);
template log_message &log_message::operator<<(const char &v);
template log_message &log_message::operator<<(const int &v);
} // namespace n
int main()
{
    n::log_message l;
    const char c = 'a';
    l << 3;
    l.operator<< <char>(c);
    return l.c - 100;
}
