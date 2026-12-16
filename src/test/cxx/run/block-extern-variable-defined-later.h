/* the header of block-extern-variable-defined-later.cpp: an inline function
   whose block-scope extern declaration names an array the main file defines
   after the include */
enum Track : unsigned char { A, B, TRACK_END };
inline unsigned char on(Track t)
{
    extern const unsigned char sig[TRACK_END];
    return sig[t];
}
