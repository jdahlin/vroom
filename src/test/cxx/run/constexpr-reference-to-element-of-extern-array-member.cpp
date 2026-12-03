struct cls { int id; };
template <int N> struct storage { cls classes[N]; };
extern const storage<3> st;
static constexpr const cls &a = st.classes[1];
static constexpr const cls *b = &st.classes[2];
static constexpr const storage<3> &c = st;
int main() { return a.id + b->id + c.classes[0].id == 3 ? 0 : 1; }
inline constexpr storage<3> st = {{{0}, {1}, {2}}};
