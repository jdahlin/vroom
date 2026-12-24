/* diag-vxx-flags: -std=c++20 -fsema2 -fsyntax-only */
/* [dcl.init.ref]/5.4.1: the temporary a reference binds is made by a
   converting constructor; an explicit conversion function is considered
   ([over.match.copy]/1.2), and T{a} is a list-initialization of its own */
struct From {
} from;
struct Made {
    explicit Made(const From &);
};
const Made &parenthesized(from);
Made &&rvalue(from);
const Made &copied = from;
const Made &listed{from};
struct Target {
    Target();
};
struct Source {
    explicit operator Target();
} source;
const Target &direct(source);
const Target &copy = source;
