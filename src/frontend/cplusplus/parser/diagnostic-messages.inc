/*
 * The parser's diagnostics (doc/PLAN-cxx-parse.md): our own, not clang's.
 * [intro.compliance]/2.2 asks for "at least one diagnostic message" for an
 * ill-formed program and leaves its text to the implementation; each
 * message names the rule or the production that was not met.
 *
 * DIAGNOSTIC(name, class, default mapping, -W group or "", format)
 */
DIAGNOSTIC(ParseExpectedClosing, "parse_expected_closing", Error, Error, "", "expected '%0' to close the '%1' on line %2")
DIAGNOSTIC(ParseMisplacedAttributes, "parse_misplaced_attributes", Error, Error, "", "an attribute list cannot appear here")
DIAGNOSTIC(ParseUnmatchedClosing, "parse_unmatched_closing", Error, Error, "", "'%0' closes nothing: there is no '%1' before it")
DIAGNOSTIC(ParseExpectedEndOfDeclaration, "parse_expected_end_of_declaration", Error, Error, "",
           "the declaration does not end: expected ';' ([dcl.pre])")
DIAGNOSTIC(ParseExpected, "parse_expected", Error, Error, "", "expected %0 ([%1])")
DIAGNOSTIC(ParseViolation, "parse_violation", Error, Error, "", "%0 ([%1])")
