/* A declaration the parser keeps as tokens (an attribute-specifier-seq
   before a using-declaration, clang's extension): the note says where the
   parse stopped and what it expected. */
int x;
namespace n {
[[deprecated]] using ::x;
}
int y = n::x;
