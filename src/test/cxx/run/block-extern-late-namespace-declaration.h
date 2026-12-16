/* the header of block-extern-late-namespace-declaration.cpp: an inline
   function whose block-scope declaration names a function the namespace
   declares later (libstdc++'s std::__terminate before <exception>) */
namespace lib {
inline int ask()
{
    int answer(int);
    return answer(4);
}
} // namespace lib
