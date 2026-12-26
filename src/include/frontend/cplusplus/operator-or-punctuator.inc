/*
 * [lex.operators]/1: preprocessing-op-or-punc, in the order of the grammar:
 *
 *     preprocessing-operator: one of
 *         '# ## %: %:%:'
 *     operator-or-punctuator: one of
 *         '{ } [ ] ( )'
 *         '<: :> <% %> ; : ...'
 *         '? :: . .* -> ->* ~'
 *         '! + - * / % ^ & |'
 *         '= += -= *= /= %= ^= &= |='
 *         '== != < > <= >= <=> && ||'
 *         '<< >> <<= >>= ++ -- ,'
 *         'and or xor not bitand bitor compl'
 *         'and_eq or_eq xor_eq not_eq'
 *
 * The alternative tokens spelled as identifiers (and, or, ...) are formed as
 * identifiers in phase 3 and become operators in phase 7 ([lex.key]/2), so
 * they are not here; lexer/keyword.h maps them.  The digraphs of [lex.digraph]
 * Table 1 name their primary token.  The last name is clang's (TokenKinds.def)
 * for comparisons with clang -dump-tokens.
 *
 * PREPROCESSING_OP_OR_PUNC(name, spelling, primary name, clang name)
 */
PREPROCESSING_OP_OR_PUNC(Hash, "#", Hash, "hash")
PREPROCESSING_OP_OR_PUNC(HashHash, "##", HashHash, "hashhash")
PREPROCESSING_OP_OR_PUNC(PercentColon, "%:", Hash, "hash")
PREPROCESSING_OP_OR_PUNC(PercentColonPercentColon, "%:%:", HashHash, "hashhash")
PREPROCESSING_OP_OR_PUNC(LeftBrace, "{", LeftBrace, "l_brace")
PREPROCESSING_OP_OR_PUNC(RightBrace, "}", RightBrace, "r_brace")
PREPROCESSING_OP_OR_PUNC(LeftBracket, "[", LeftBracket, "l_square")
PREPROCESSING_OP_OR_PUNC(RightBracket, "]", RightBracket, "r_square")
PREPROCESSING_OP_OR_PUNC(LeftParenthesis, "(", LeftParenthesis, "l_paren")
PREPROCESSING_OP_OR_PUNC(RightParenthesis, ")", RightParenthesis, "r_paren")
PREPROCESSING_OP_OR_PUNC(LessColon, "<:", LeftBracket, "l_square")
PREPROCESSING_OP_OR_PUNC(ColonGreater, ":>", RightBracket, "r_square")
PREPROCESSING_OP_OR_PUNC(LessPercent, "<%", LeftBrace, "l_brace")
PREPROCESSING_OP_OR_PUNC(PercentGreater, "%>", RightBrace, "r_brace")
PREPROCESSING_OP_OR_PUNC(Semicolon, ";", Semicolon, "semi")
PREPROCESSING_OP_OR_PUNC(Colon, ":", Colon, "colon")
PREPROCESSING_OP_OR_PUNC(Ellipsis, "...", Ellipsis, "ellipsis")
PREPROCESSING_OP_OR_PUNC(Question, "?", Question, "question")
PREPROCESSING_OP_OR_PUNC(ColonColon, "::", ColonColon, "coloncolon")
PREPROCESSING_OP_OR_PUNC(Dot, ".", Dot, "period")
PREPROCESSING_OP_OR_PUNC(DotStar, ".*", DotStar, "periodstar")
PREPROCESSING_OP_OR_PUNC(Arrow, "->", Arrow, "arrow")
PREPROCESSING_OP_OR_PUNC(ArrowStar, "->*", ArrowStar, "arrowstar")
PREPROCESSING_OP_OR_PUNC(Tilde, "~", Tilde, "tilde")
PREPROCESSING_OP_OR_PUNC(Exclamation, "!", Exclamation, "exclaim")
PREPROCESSING_OP_OR_PUNC(Plus, "+", Plus, "plus")
PREPROCESSING_OP_OR_PUNC(Minus, "-", Minus, "minus")
PREPROCESSING_OP_OR_PUNC(Star, "*", Star, "star")
PREPROCESSING_OP_OR_PUNC(Slash, "/", Slash, "slash")
PREPROCESSING_OP_OR_PUNC(Percent, "%", Percent, "percent")
PREPROCESSING_OP_OR_PUNC(Caret, "^", Caret, "caret")
PREPROCESSING_OP_OR_PUNC(Ampersand, "&", Ampersand, "amp")
PREPROCESSING_OP_OR_PUNC(Bar, "|", Bar, "pipe")
PREPROCESSING_OP_OR_PUNC(Equal, "=", Equal, "equal")
PREPROCESSING_OP_OR_PUNC(PlusEqual, "+=", PlusEqual, "plusequal")
PREPROCESSING_OP_OR_PUNC(MinusEqual, "-=", MinusEqual, "minusequal")
PREPROCESSING_OP_OR_PUNC(StarEqual, "*=", StarEqual, "starequal")
PREPROCESSING_OP_OR_PUNC(SlashEqual, "/=", SlashEqual, "slashequal")
PREPROCESSING_OP_OR_PUNC(PercentEqual, "%=", PercentEqual, "percentequal")
PREPROCESSING_OP_OR_PUNC(CaretEqual, "^=", CaretEqual, "caretequal")
PREPROCESSING_OP_OR_PUNC(AmpersandEqual, "&=", AmpersandEqual, "ampequal")
PREPROCESSING_OP_OR_PUNC(BarEqual, "|=", BarEqual, "pipeequal")
PREPROCESSING_OP_OR_PUNC(EqualEqual, "==", EqualEqual, "equalequal")
PREPROCESSING_OP_OR_PUNC(ExclamationEqual, "!=", ExclamationEqual, "exclaimequal")
PREPROCESSING_OP_OR_PUNC(Less, "<", Less, "less")
PREPROCESSING_OP_OR_PUNC(Greater, ">", Greater, "greater")
PREPROCESSING_OP_OR_PUNC(LessEqual, "<=", LessEqual, "lessequal")
PREPROCESSING_OP_OR_PUNC(GreaterEqual, ">=", GreaterEqual, "greaterequal")
PREPROCESSING_OP_OR_PUNC(Spaceship, "<=>", Spaceship, "spaceship")
PREPROCESSING_OP_OR_PUNC(AmpersandAmpersand, "&&", AmpersandAmpersand, "ampamp")
PREPROCESSING_OP_OR_PUNC(BarBar, "||", BarBar, "pipepipe")
PREPROCESSING_OP_OR_PUNC(LessLess, "<<", LessLess, "lessless")
PREPROCESSING_OP_OR_PUNC(GreaterGreater, ">>", GreaterGreater, "greatergreater")
PREPROCESSING_OP_OR_PUNC(LessLessEqual, "<<=", LessLessEqual, "lesslessequal")
PREPROCESSING_OP_OR_PUNC(GreaterGreaterEqual, ">>=", GreaterGreaterEqual, "greatergreaterequal")
PREPROCESSING_OP_OR_PUNC(PlusPlus, "++", PlusPlus, "plusplus")
PREPROCESSING_OP_OR_PUNC(MinusMinus, "--", MinusMinus, "minusminus")
PREPROCESSING_OP_OR_PUNC(Comma, ",", Comma, "comma")
/* clang extensions ([intro.compliance]/8): Objective-C's '@' as a token */
PREPROCESSING_OP_OR_PUNC(At, "@", At, "at")
