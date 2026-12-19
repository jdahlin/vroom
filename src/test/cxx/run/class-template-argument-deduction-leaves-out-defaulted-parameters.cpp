/* [over.match.class.deduct]/1.1: the implicit guide of a constructor has its
   parameters, the ones with default arguments too: reader(c) deduces from the
   first only (Boost.Cobalt's channel_reader(c, loc = BOOST_CURRENT_LOCATION)) */
template <class T> struct chan {
    T v;
};

template <class T> struct reader {
    reader(chan<T> &c, const int &loc = 7) : c_(&c), loc_(loc) {}
    chan<T> *c_;
    int loc_;
};

int main()
{
    chan<int> c{3};
    auto r = reader(c);
    auto s = reader(c, 5);
    return r.c_->v + r.loc_ + s.loc_ == 15 ? 0 : 1;
}
