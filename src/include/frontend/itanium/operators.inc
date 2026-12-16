/*
 * The operator encodings, the one table of them: the name of an operator
 * function, and the operator of an expression (the <unary operator-name>,
 * <binary operator-name> and <ternary operator-name> of expressions).
 * [abi:mangling-operator]:
 *
 *     <operator-name> ::= nw  # new
 *                     ::= na  # new[]
 *                     ::= dl  # delete
 *                     ::= da  # delete[]
 *                     ::= aw  # co_await
 *                     ::= ps  # + (unary)
 *                     ::= ng  # - (unary)
 *                     ::= ad  # & (unary)
 *                     ::= de  # * (unary)
 *                     ::= co  # ~
 *                     ::= pl  # +
 *                     ::= mi  # -
 *                     ::= ml  # *
 *                     ::= dv  # /
 *                     ::= rm  # %
 *                     ::= an  # &
 *                     ::= or  # |
 *                     ::= eo  # ^
 *                     ::= aS  # =
 *                     ::= pL  # +=
 *                     ::= mI  # -=
 *                     ::= mL  # *=
 *                     ::= dV  # /=
 *                     ::= rM  # %=
 *                     ::= aN  # &=
 *                     ::= oR  # |=
 *                     ::= eO  # ^=
 *                     ::= ls  # <<
 *                     ::= lS  # <<=
 *                     ::= eq  # ==
 *                     ::= ne  # !=
 *                     ::= lt  # <
 *                     ::= le  # <=
 *                     ::= ss  # <=>
 *                     ::= nt  # !
 *                     ::= aa  # &&
 *                     ::= oo  # ||
 *                     ::= pp  # ++ (postfix in <expression> context)
 *                     ::= mm  # -- (postfix in <expression> context)
 *                     ::= cm  # ,
 *                     ::= pm  # ->*
 *                     ::= pt  # ->
 *                     ::= cl  # ()
 *                     ::= ix  # []
 *                     ::= qu  # ?
 *
 * and rs (>>), rS (>>=), gt (>) and ge (>=), which the section's table has
 * and work/spec/itanium-abi-grammar.tsv's extraction of it lacks.
 *
 * ITANIUM_OPERATOR(name, code, arity, token): the section's table, in its
 * order (a name starts with its code: nt_logical_not is nt);
 * arity its operand count (0 for the allocation functions and the
 * call, whose count varies), token the preprocessing_op_or_punc the
 * operator is written with (count: none, an allocation function or
 * co_await, a keyword).
 */
ITANIUM_OPERATOR(NwNew, "nw", 0, Count)
ITANIUM_OPERATOR(NaNewArray, "na", 0, Count)
ITANIUM_OPERATOR(DlDelete, "dl", 0, Count)
ITANIUM_OPERATOR(DaDeleteArray, "da", 0, Count)
ITANIUM_OPERATOR(AwCoAwait, "aw", 1, Count)
ITANIUM_OPERATOR(PsUnaryPlus, "ps", 1, Plus)
ITANIUM_OPERATOR(NgNegate, "ng", 1, Minus)
ITANIUM_OPERATOR(AdAddressOf, "ad", 1, Ampersand)
ITANIUM_OPERATOR(DeDereference, "de", 1, Star)
ITANIUM_OPERATOR(CoComplement, "co", 1, Tilde)
ITANIUM_OPERATOR(PlPlus, "pl", 2, Plus)
ITANIUM_OPERATOR(MiMinus, "mi", 2, Minus)
ITANIUM_OPERATOR(MlMultiply, "ml", 2, Star)
ITANIUM_OPERATOR(DvDivide, "dv", 2, Slash)
ITANIUM_OPERATOR(RmRemainder, "rm", 2, Percent)
ITANIUM_OPERATOR(AnBitwiseAnd, "an", 2, Ampersand)
ITANIUM_OPERATOR(OrBitwiseOr, "or", 2, Bar)
ITANIUM_OPERATOR(EoExclusiveOr, "eo", 2, Caret)
ITANIUM_OPERATOR(ASAssign, "aS", 2, Equal)
ITANIUM_OPERATOR(PLPlusAssign, "pL", 2, PlusEqual)
ITANIUM_OPERATOR(MIMinusAssign, "mI", 2, MinusEqual)
ITANIUM_OPERATOR(MLMultiplyAssign, "mL", 2, StarEqual)
ITANIUM_OPERATOR(DVDivideAssign, "dV", 2, SlashEqual)
ITANIUM_OPERATOR(RMRemainderAssign, "rM", 2, PercentEqual)
ITANIUM_OPERATOR(ANAndAssign, "aN", 2, AmpersandEqual)
ITANIUM_OPERATOR(OROrAssign, "oR", 2, BarEqual)
ITANIUM_OPERATOR(EOExclusiveOrAssign, "eO", 2, CaretEqual)
ITANIUM_OPERATOR(LsLeftShift, "ls", 2, LessLess)
ITANIUM_OPERATOR(RsRightShift, "rs", 2, GreaterGreater)
ITANIUM_OPERATOR(LSLeftShiftAssign, "lS", 2, LessLessEqual)
ITANIUM_OPERATOR(RSRightShiftAssign, "rS", 2, GreaterGreaterEqual)
ITANIUM_OPERATOR(EqEqual, "eq", 2, EqualEqual)
ITANIUM_OPERATOR(NeNotEqual, "ne", 2, ExclamationEqual)
ITANIUM_OPERATOR(LtLess, "lt", 2, Less)
ITANIUM_OPERATOR(GtGreater, "gt", 2, Greater)
ITANIUM_OPERATOR(LeLessEqual, "le", 2, LessEqual)
ITANIUM_OPERATOR(GeGreaterEqual, "ge", 2, GreaterEqual)
ITANIUM_OPERATOR(SsThreeWayCompare, "ss", 2, Spaceship)
ITANIUM_OPERATOR(NtLogicalNot, "nt", 1, Exclamation)
ITANIUM_OPERATOR(AaLogicalAnd, "aa", 2, AmpersandAmpersand)
ITANIUM_OPERATOR(OoLogicalOr, "oo", 2, BarBar)
ITANIUM_OPERATOR(PpIncrement, "pp", 1, PlusPlus)
ITANIUM_OPERATOR(MmDecrement, "mm", 1, MinusMinus)
ITANIUM_OPERATOR(CmComma, "cm", 2, Comma)
ITANIUM_OPERATOR(PmPointerToMember, "pm", 2, ArrowStar)
ITANIUM_OPERATOR(PtArrow, "pt", 2, Arrow)
ITANIUM_OPERATOR(DsDotStar, "ds", 2, DotStar)
ITANIUM_OPERATOR(ClCall, "cl", 0, LeftParenthesis)
ITANIUM_OPERATOR(IxSubscript, "ix", 2, LeftBracket)
ITANIUM_OPERATOR(QuConditional, "qu", 3, Question)
