// Member functions declared through a member typedef of a function type, written
// with a function declarator, are no dependent function types ([temp.spec]/8;
// boost/wave/cpplexer/detect_include_guards.hpp state_type).
template <class Token> struct G {
    typedef Token &state_type(Token &t);
    state_type state_0, state_1;
    Token &state_0b(Token &t) { return t; }
};
template <class Token> Token &G<Token>::state_0(Token &t) { return t; }
template <class Token> Token &G<Token>::state_1(Token &t) { return t; }
int main() { G<int> g; int a = 4; return g.state_0(a) + g.state_1(a) == 8 ? 0 : 1; }
