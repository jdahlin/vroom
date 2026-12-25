/* sema2: the unit an explicit instantiation declaration of a thread_local
 * variable template is in does not define its initialization function: _ZTH
 * is weak and undefined, asked for before it is called.
 *
 * Why: it was defined too, a second strong definition beside that of the unit
 * with the explicit instantiation definition ([temp.explicit]/13).
 *
 * TARGET: x86_64-linux-gnu
 * LEVEL: -O2
 * FLAGS: -std=c++20 -fsema2
 * MATCH: _ZTW1vIlE: \.weak\t_ZTH1vIlE
 */
int first();
template <class T> thread_local T v = first();
extern template thread_local long v<long>;
long read()
{
    return v<long>;
}
