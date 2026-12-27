#ifndef LEANING_LATE_H
#define LEANING_LATE_H
struct Late;
template <typename T> concept Sized = requires { sizeof(T); };
template <typename T, typename = void> struct Size {
    static constexpr int known = 2;
};
template <typename T> struct Size<T, decltype(void(sizeof(T)))> {
    static constexpr int known = 1;
};
int pick(const Late *);
#endif
