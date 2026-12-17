/* strict C: a trigraph is replaced after R" too, which starts no raw string */
#define S(x) #x
const char *s = S(R"(??=)");
