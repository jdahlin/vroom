/* diag-vxx-flags: -std=c++20 -fsema2 */
/* sema2: [temp.over.link]/5: the casts a requires-expression writes are
   part of it, though they convert alike: two templates, a call of them
   ambiguous; renaming a parameter keeps them one */
template <class T>
    requires requires(int i) {
        static_cast<long>(i);
        sizeof(T);
    }
int cast(T);
template <class T>
    requires requires(int i) {
        (long)i;
        sizeof(T);
    }
int cast(T);
template <class T>
    requires requires(int i) {
        (void)i;
        sizeof(T);
    }
int discarded(T);
template <class T>
    requires requires(int i) {
        static_cast<void>(i);
        sizeof(T);
    }
int discarded(T);
int a = cast(0);
int b = discarded(0);

template <class T>
    requires requires(int i) {
        static_cast<long>(i);
        sizeof(T);
    }
int renamed(T);
template <class T>
    requires requires(int j) {
        static_cast<long>(j);
        sizeof(T);
    }
int renamed(T);
int c = renamed(0);
