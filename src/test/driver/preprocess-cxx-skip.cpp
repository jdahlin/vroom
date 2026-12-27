// C++ front end, skipped groups: the lines passed over without lexing must not
// hide or make a directive
#if 0
plain line with ' an apostrophe and a * star
text /* a comment over lines
#endif (inside the comment)
*/ more
a splice \
#endif (spliced on)
R"x(
#endif (inside a raw string)
)x"
// a line comment ending in a splice \
#endif (part of the comment)
      # if 0
  %: endif
/* before */ #else
int reached;
#endif
#if 1
int taken;
#else
   "a string" 'c' // comment
#endif
int after;
