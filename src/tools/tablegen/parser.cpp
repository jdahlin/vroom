/* The lexer and the parser: .td text to classes, multiclasses and statements.
 * Classes and multiclasses are registered as they are parsed; the statements
 * that define records run at once (Database::execute), in file order, as
 * llvm-tblgen does. */
#include "tablegen.h"

#include <algorithm>
#include <cctype>
#include <fstream>
#include <iterator>

namespace tablegen
{
namespace
{
struct Token {
    enum Kind : uint8_t { eof, id, integer, str, code, op, dollar, sym };
    Kind kind = eof;
    unsigned line = 0;
    std::string_view text; /* str, code: raw inner text */
    int64_t number = 0;
};

bool id_start(char c)
{
    return std::isalpha(static_cast<unsigned char>(c)) || c == '_';
}

bool id_char(char c)
{
    return std::isalnum(static_cast<unsigned char>(c)) || c == '_';
}

[[noreturn]] void fail_at(const fs::path &path, unsigned line,
                          const std::string &message)
{
    throw Error(path.string() + ":" + std::to_string(line) + ": " + message);
}

std::vector<Token> tokenize(const std::string &source, const fs::path &path,
                            const std::set<std::string> &defines)
{
    std::vector<Token> tokens;
    tokens.reserve(source.size() / 4);
    std::set<std::string> defined = defines;
    /* #ifdef stack: (this branch live, parent live, branch taken) */
    struct Branch {
        bool live, parent, taken;
    };
    std::vector<Branch> branches;
    auto live = [&] { return branches.empty() || branches.back().live; };
    const char *p = source.data();
    const char *end = p + source.size();
    unsigned line = 1;
    bool line_start = true;
    while (p < end) {
        char c = *p;
        if (c == '\n') {
            ++line;
            ++p;
            line_start = true;
            continue;
        }
        if (std::isspace(static_cast<unsigned char>(c))) {
            ++p;
            continue;
        }
        if (c == '/' && p + 1 < end && p[1] == '/') {
            while (p < end && *p != '\n')
                ++p;
            continue;
        }
        if (c == '/' && p + 1 < end && p[1] == '*') {
            p += 2;
            while (p + 1 < end && !(p[0] == '*' && p[1] == '/')) {
                if (*p == '\n')
                    ++line;
                ++p;
            }
            p += 2;
            continue;
        }
        if (c == '#' && line_start) {
            const char *q = p + 1;
            while (q < end && std::isspace(static_cast<unsigned char>(*q)) &&
                   *q != '\n')
                ++q;
            const char *word = q;
            while (q < end && id_char(*q))
                ++q;
            std::string directive(word, q);
            const char *arg = q;
            while (arg < end && (*arg == ' ' || *arg == '\t'))
                ++arg;
            const char *arg_end = arg;
            while (arg_end < end && id_char(*arg_end))
                ++arg_end;
            std::string name(arg, arg_end);
            bool known = true;
            if (directive == "ifdef" || directive == "ifndef") {
                bool test = defined.contains(name);
                if (directive == "ifndef")
                    test = !test;
                bool parent = live();
                branches.push_back({parent && test, parent, test});
            } else if (directive == "else") {
                if (branches.empty())
                    fail_at(path, line, "#else without #ifdef");
                auto &b = branches.back();
                b.live = b.parent && !b.taken;
                b.taken = true;
            } else if (directive == "endif") {
                if (branches.empty())
                    fail_at(path, line, "#endif without #ifdef");
                branches.pop_back();
            } else if (directive == "define") {
                if (live())
                    defined.insert(name);
            } else {
                known = false;
            }
            if (known) {
                while (p < end && *p != '\n')
                    ++p;
                continue;
            }
        }
        line_start = false;
        if (!live()) {
            ++p;
            continue;
        }
        Token token;
        token.line = line;
        if (id_start(c)) {
            const char *q = p;
            while (q < end && id_char(*q))
                ++q;
            token.kind = Token::id;
            token.text = std::string_view(p, q - p);
            p = q;
        } else if (std::isdigit(static_cast<unsigned char>(c))) {
            const char *q = p;
            while (q < end && id_char(*q))
                ++q;
            std::string_view word(p, q - p);
            int base = 10;
            std::string_view digits = word;
            if (word.size() > 2 && word[0] == '0' &&
                (word[1] == 'x' || word[1] == 'X')) {
                base = 16;
                digits = word.substr(2);
            } else if (word.size() > 2 && word[0] == '0' &&
                       (word[1] == 'b' || word[1] == 'B')) {
                base = 2;
                digits = word.substr(2);
            }
            uint64_t value = 0;
            bool number = true;
            for (char d : digits) {
                int digit = 99;
                if (std::isdigit(static_cast<unsigned char>(d)))
                    digit = d - '0';
                else if (std::isxdigit(static_cast<unsigned char>(d)))
                    digit = std::tolower(d) - 'a' + 10;
                if (digit >= base) {
                    number = false;
                    break;
                }
                value = value * base + digit;
            }
            if (number) {
                token.kind = Token::integer;
                token.number = static_cast<int64_t>(value);
                token.text = word;
            } else {
                /* an identifier that starts with a digit: NAME#8rm */
                token.kind = Token::id;
                token.text = word;
            }
            p = q;
        } else if (c == '"') {
            const char *q = p + 1;
            while (q < end && *q != '"') {
                if (*q == '\\')
                    ++q;
                if (*q == '\n')
                    ++line;
                ++q;
            }
            if (q >= end)
                fail_at(path, token.line, "unterminated string");
            token.kind = Token::str;
            token.text = std::string_view(p + 1, q - p - 1);
            p = q + 1;
        } else if (c == '[' && p + 1 < end && p[1] == '{') {
            const char *q = p + 2;
            while (q + 1 < end && !(q[0] == '}' && q[1] == ']')) {
                if (*q == '\n')
                    ++line;
                ++q;
            }
            if (q + 1 >= end)
                fail_at(path, token.line, "unterminated code block");
            token.kind = Token::code;
            token.text = std::string_view(p + 2, q - p - 2);
            p = q + 2;
        } else if (c == '!' && p + 1 < end && id_start(p[1])) {
            const char *q = p + 1;
            while (q < end && id_char(*q))
                ++q;
            token.kind = Token::op;
            token.text = std::string_view(p + 1, q - p - 1);
            p = q;
        } else if (c == '$' && p + 1 < end && id_start(p[1])) {
            const char *q = p + 1;
            while (q < end && id_char(*q))
                ++q;
            token.kind = Token::dollar;
            token.text = std::string_view(p + 1, q - p - 1);
            p = q;
        } else if (c == '.' && p + 2 < end && p[1] == '.' && p[2] == '.') {
            token.kind = Token::sym;
            token.text = std::string_view(p, 3);
            p += 3;
        } else if (std::string_view("{}[]()<>,;:=.#?-+!").find(c) !=
                   std::string_view::npos) {
            token.kind = Token::sym;
            token.text = std::string_view(p, 1);
            ++p;
        } else {
            fail_at(path, line,
                    std::string("unexpected character '") + c + "'");
        }
        tokens.push_back(token);
    }
    Token eof;
    eof.line = line;
    tokens.push_back(eof);
    return tokens;
}

std::string unescape(std::string_view raw)
{
    std::string result;
    result.reserve(raw.size());
    for (size_t i = 0; i < raw.size(); ++i) {
        char c = raw[i];
        if (c != '\\' || i + 1 == raw.size()) {
            result += c;
            continue;
        }
        c = raw[++i];
        switch (c) {
        case 'n':
            result += '\n';
            break;
        case 't':
            result += '\t';
            break;
        case 'r':
            result += '\r';
            break;
        default:
            result += c; /* \\ \" \' */
            break;
        }
    }
    return result;
}
} // namespace

class Parser
{
    Database &db;
    fs::path path;
    std::vector<Token> tokens;
    size_t position = 0;
    const std::string *file_name = nullptr;

    [[noreturn]] void fail(const std::string &message) const
    {
        fail_at(path, tokens[position].line, message);
    }

    const Token &peek(size_t ahead = 0) const
    {
        size_t at = std::min(position + ahead, tokens.size() - 1);
        return tokens[at];
    }

    bool at_sym(std::string_view text, size_t ahead = 0) const
    {
        const auto &t = peek(ahead);
        return t.kind == Token::sym && t.text == text;
    }

    bool at_id(std::string_view text, size_t ahead = 0) const
    {
        const auto &t = peek(ahead);
        return t.kind == Token::id && t.text == text;
    }

    bool take_sym(std::string_view text)
    {
        if (!at_sym(text))
            return false;
        ++position;
        return true;
    }

    bool take_id(std::string_view text)
    {
        if (!at_id(text))
            return false;
        ++position;
        return true;
    }

    void expect_sym(std::string_view text)
    {
        if (!take_sym(text))
            fail("expected '" + std::string(text) + "'");
    }

    void expect_id(std::string_view text)
    {
        if (!take_id(text))
            fail("expected '" + std::string(text) + "'");
    }

    std::string identifier()
    {
        if (peek().kind != Token::id)
            fail("expected identifier");
        return std::string(tokens[position++].text);
    }

    Expr *make(Expr::Kind kind)
    {
        Expr &e = db.expressions.emplace_back();
        e.kind = kind;
        e.line = peek().line;
        return &e;
    }

    Type *make_type(Type::Kind kind)
    {
        Type &t = db.types.emplace_back();
        t.kind = kind;
        return &t;
    }

    std::string location() const
    {
        return path.string() + ":" + std::to_string(peek().line);
    }

    const Type *parse_type()
    {
        auto name = identifier();
        if (name == "bit")
            return make_type(Type::bit);
        if (name == "int")
            return make_type(Type::integer);
        if (name == "string")
            return make_type(Type::string);
        if (name == "code")
            return make_type(Type::code);
        if (name == "dag")
            return make_type(Type::dag);
        if (name == "bits") {
            expect_sym("<");
            if (peek().kind != Token::integer)
                fail("expected a width");
            auto *t = make_type(Type::bits);
            t->width = static_cast<unsigned>(tokens[position++].number);
            expect_sym(">");
            return t;
        }
        if (name == "list") {
            expect_sym("<");
            auto *t = make_type(Type::list);
            t->element = parse_type();
            expect_sym(">");
            return t;
        }
        auto *t = make_type(Type::record);
        t->name = name;
        return t;
    }

    /* a range list: 7-0, 3, 0...3 */
    std::vector<Range> parse_ranges(std::string_view close)
    {
        std::vector<Range> ranges;
        do {
            Range r;
            r.start = parse_value();
            if (take_sym("-") || take_sym("..."))
                r.end = parse_value();
            ranges.push_back(r);
        } while (take_sym(","));
        expect_sym(close);
        return ranges;
    }

    bool value_ends() const
    {
        const auto &t = peek();
        if (t.kind == Token::eof)
            return true;
        if (t.kind == Token::sym)
            return std::string_view(",;)}]>:{").find(t.text[0]) !=
                       std::string_view::npos &&
                   t.text.size() == 1;
        return t.kind == Token::id && t.text == "in";
    }

    const Expr *parse_value(bool name_mode = false)
    {
        const Expr *lhs = parse_suffixed(name_mode);
        while (take_sym("#")) {
            const Expr *rhs;
            if (value_ends()) {
                auto *empty = make(Expr::string);
                rhs = empty;
            } else {
                auto *right = parse_suffixed(name_mode);
                if (right->kind == Expr::var && right->number == 0)
                    const_cast<Expr *>(right)->number = 2;
                rhs = right;
            }
            auto *paste = make(Expr::paste);
            paste->args = {lhs, rhs};
            lhs = paste;
        }
        return lhs;
    }

    const Expr *parse_suffixed(bool name_mode)
    {
        const Expr *base = parse_simple(name_mode);
        for (;;) {
            if (at_sym(".") && peek(1).kind == Token::id) {
                ++position;
                auto *f = make(Expr::field);
                f->text = identifier();
                f->args = {base};
                base = f;
            } else if (!name_mode && at_sym("{")) {
                ++position;
                auto *s = make(Expr::slice);
                s->args = {base};
                s->ranges = parse_ranges("}");
                base = s;
            } else if (at_sym("[")) {
                ++position;
                auto *s = make(Expr::index);
                s->args = {base};
                s->ranges = parse_ranges("]");
                base = s;
            } else {
                return base;
            }
        }
    }

    /* arguments of Class<...>: values, then `name = value` */
    std::vector<const Expr *> parse_arguments(std::string_view close,
                                              std::vector<std::string> &names)
    {
        std::vector<const Expr *> values;
        if (take_sym(close))
            return values;
        do {
            if (at_sym(close))
                break;
            std::string name;
            if (peek().kind == Token::id && at_sym("=", 1)) {
                name = identifier();
                ++position;
            }
            names.push_back(name);
            values.push_back(parse_value());
        } while (take_sym(","));
        expect_sym(close);
        return values;
    }

    std::vector<const Expr *> parse_values(std::string_view close)
    {
        std::vector<const Expr *> values;
        if (take_sym(close))
            return values;
        do {
            if (at_sym(close))
                break;
            values.push_back(parse_value());
        } while (take_sym(","));
        expect_sym(close);
        return values;
    }

    const Expr *parse_simple(bool name_mode)
    {
        const auto &t = peek();
        switch (t.kind) {
        case Token::integer: {
            auto *e = make(Expr::integer);
            const auto &word = tokens[position].text;
            if (word.size() > 2 && word[0] == '0' &&
                (word[1] == 'b' || word[1] == 'B'))
                e->width = static_cast<unsigned>(word.size() - 2);
            e->number = tokens[position++].number;
            return e;
        }
        case Token::str: {
            auto *e = make(Expr::string);
            while (peek().kind == Token::str)
                e->text += unescape(tokens[position++].text);
            return e;
        }
        case Token::code: {
            auto *e = make(Expr::code);
            e->text = std::string(tokens[position++].text);
            return e;
        }
        case Token::op:
            return parse_operator();
        case Token::dollar:
            fail("unexpected $" + std::string(t.text));
        case Token::sym:
            break;
        case Token::id:
            return parse_identifier(name_mode);
        case Token::eof:
            fail("unexpected end of file");
        }
        if (take_sym("-")) {
            if (peek().kind != Token::integer)
                fail("expected a number after '-'");
            auto *e = make(Expr::integer);
            e->number = -tokens[position++].number;
            return e;
        }
        if (take_sym("+")) {
            if (peek().kind != Token::integer)
                fail("expected a number after '+'");
            auto *e = make(Expr::integer);
            e->number = tokens[position++].number;
            return e;
        }
        if (take_sym("?"))
            return make(Expr::unset);
        if (!name_mode && at_sym("{")) {
            ++position;
            auto *e = make(Expr::bits);
            e->args = parse_values("}");
            return e;
        }
        if (take_sym("[")) {
            auto *e = make(Expr::list);
            e->args = parse_values("]");
            if (at_sym("<")) {
                ++position;
                e->type = parse_type();
                expect_sym(">");
            }
            return e;
        }
        if (take_sym("("))
            return parse_dag();
        fail("unexpected '" + std::string(t.text) + "'");
    }

    const Expr *parse_identifier(bool name_mode)
    {
        auto name = identifier();
        if (name == "true" || name == "false") {
            auto *e = make(Expr::integer);
            e->number = name == "true";
            return e;
        }
        if (at_sym("<") && db.find_class(name)) {
            ++position;
            auto *e = make(Expr::instance);
            e->text = name;
            e->args = parse_arguments(">", e->names);
            return e;
        }
        auto *e = make(Expr::var);
        e->text = name;
        /* in a record name an identifier no scope binds is its own text */
        if (name_mode)
            e->number = 1;
        return e;
    }

    const Expr *parse_operator()
    {
        auto *e = make(Expr::op);
        e->text = std::string(tokens[position++].text);
        if (take_sym("<")) {
            e->type = parse_type();
            expect_sym(">");
        }
        expect_sym("(");
        if (e->text == "switch") {
            e->args.push_back(parse_value());
            while (take_sym(",")) {
                if (at_sym(")"))
                    break;
                e->args.push_back(parse_value());
                if (take_sym(":"))
                    e->args.push_back(parse_value());
            }
            expect_sym(")");
        } else if (e->text == "cond") {
            do {
                if (at_sym(")"))
                    break;
                e->args.push_back(parse_value());
                expect_sym(":");
                e->args.push_back(parse_value());
            } while (take_sym(","));
            expect_sym(")");
        } else {
            e->args = parse_values(")");
        }
        return e;
    }

    const Expr *parse_dag()
    {
        auto *e = make(Expr::dag);
        e->args.push_back(parse_value());
        e->names.push_back("");
        if (take_sym(":")) {
            if (peek().kind != Token::dollar)
                fail("expected $name");
            e->names.back() = std::string(tokens[position++].text);
        }
        if (!at_sym(")")) {
            do {
                if (at_sym(")"))
                    break;
                if (peek().kind == Token::dollar) {
                    e->args.push_back(make(Expr::unset));
                    e->names.push_back(std::string(tokens[position++].text));
                    continue;
                }
                e->args.push_back(parse_value());
                e->names.push_back("");
                if (take_sym(":")) {
                    if (peek().kind != Token::dollar)
                        fail("expected $name");
                    e->names.back() = std::string(tokens[position++].text);
                }
            } while (take_sym(","));
        }
        expect_sym(")");
        return e;
    }

    std::vector<Param> parse_params()
    {
        std::vector<Param> params;
        if (!take_sym("<"))
            return params;
        do {
            Param param;
            param.type = parse_type();
            param.name = identifier();
            if (take_sym("="))
                param.fallback = parse_value();
            params.push_back(std::move(param));
        } while (take_sym(","));
        expect_sym(">");
        return params;
    }

    std::vector<ParentRef> parse_parents(bool classes)
    {
        std::vector<ParentRef> parents;
        if (!take_sym(":"))
            return parents;
        do {
            ParentRef parent;
            parent.name = identifier();
            if (take_sym("<"))
                parent.args = parse_arguments(">", parent.names);
            if (classes) {
                parent.cls = db.find_class(parent.name);
                if (!parent.cls)
                    fail("unknown class " + parent.name);
            }
            parents.push_back(std::move(parent));
        } while (take_sym(","));
        return parents;
    }

    void skip_to_semicolon()
    {
        while (!take_sym(";")) {
            if (peek().kind == Token::eof)
                fail("unterminated statement");
            ++position;
        }
    }

    void parse_body(ClassDef &cls)
    {
        if (take_sym(";"))
            return;
        expect_sym("{");
        while (!take_sym("}")) {
            FieldStmt field;
            if (take_id("let")) {
                field.kind = FieldStmt::let;
                field.name = identifier();
                if (take_sym("{"))
                    field.ranges = parse_ranges("}");
                expect_sym("=");
                field.value = parse_value();
                expect_sym(";");
            } else if (take_id("defvar")) {
                field.kind = FieldStmt::defvar;
                field.name = identifier();
                expect_sym("=");
                field.value = parse_value();
                expect_sym(";");
            } else if (take_id("assert")) {
                skip_to_semicolon();
                continue;
            } else {
                take_id("field");
                field.type = parse_type();
                field.name = identifier();
                if (take_sym("="))
                    field.value = parse_value();
                expect_sym(";");
            }
            cls.fields.push_back(std::move(field));
        }
        for (unsigned i = 0; i < cls.fields.size(); ++i)
            cls.index[cls.fields[i].name].push_back(i);
    }

    Stmt *make_stmt(Stmt::Kind kind)
    {
        Stmt &s = db.statements.emplace_back();
        s.kind = kind;
        s.line = peek().line;
        s.file = file_name;
        return &s;
    }

    /* a statement or a { block } */
    std::vector<const Stmt *> parse_block(bool top)
    {
        std::vector<const Stmt *> block;
        if (take_sym("{")) {
            while (!take_sym("}")) {
                if (peek().kind == Token::eof)
                    fail("unterminated block");
                if (auto *s = parse_statement(top))
                    block.push_back(s);
            }
        } else if (auto *s = parse_statement(top)) {
            block.push_back(s);
        }
        return block;
    }

    const Stmt *parse_statement(bool top)
    {
        auto line = peek().line;
        if (take_id("include")) {
            if (peek().kind != Token::str)
                fail("expected a file name");
            auto name = unescape(tokens[position++].text);
            auto *s = make_stmt(Stmt::include);
            s->line = line;
            s->block = include(name);
            return s;
        }
        if (take_id("assert")) {
            skip_to_semicolon();
            return nullptr;
        }
        if (take_id("class")) {
            auto name = identifier();
            auto it = db.classes.find(name);
            ClassDef *cls = nullptr;
            if (it == db.classes.end()) {
                cls = &db.class_defs.emplace_back();
                cls->name = name;
                db.classes[name] = cls;
            } else {
                cls = it->second;
            }
            cls->location = location();
            cls->params = parse_params();
            cls->parents = parse_parents(true);
            parse_body(*cls);
            auto *s = make_stmt(Stmt::classdef);
            s->line = line;
            s->body = cls;
            return s;
        }
        if (take_id("multiclass")) {
            auto &mc = db.multiclass_defs.emplace_back();
            mc.name = identifier();
            mc.params = parse_params();
            mc.parents = parse_parents(false);
            if (!take_sym(";")) {
                expect_sym("{");
                while (!take_sym("}")) {
                    if (peek().kind == Token::eof)
                        fail("unterminated multiclass");
                    if (auto *s = parse_statement(false))
                        mc.body.push_back(s);
                }
            }
            db.multiclasses[mc.name] = &mc;
            auto *s = make_stmt(Stmt::multiclassdef);
            s->line = line;
            s->multiclass = &mc;
            return s;
        }
        if (take_id("def")) {
            auto *s = make_stmt(Stmt::def);
            s->line = line;
            if (!at_sym(":") && !at_sym(";") && !at_sym("{"))
                s->name = parse_value(true);
            auto &body = db.class_defs.emplace_back();
            body.location = path.string() + ":" + std::to_string(line);
            body.parents = parse_parents(true);
            parse_body(body);
            s->body = &body;
            return s;
        }
        if (take_id("defm")) {
            auto *s = make_stmt(Stmt::defm);
            s->line = line;
            if (!at_sym(":"))
                s->name = parse_value(true);
            s->parents = parse_parents(false);
            expect_sym(";");
            return s;
        }
        if (take_id("let")) {
            auto *s = make_stmt(Stmt::let);
            s->line = line;
            do {
                LetBinding binding;
                binding.name = identifier();
                if (take_sym("{"))
                    binding.ranges = parse_ranges("}");
                expect_sym("=");
                binding.value = parse_value();
                s->lets.push_back(std::move(binding));
            } while (take_sym(","));
            expect_id("in");
            s->block = parse_block(top);
            return s;
        }
        if (take_id("foreach")) {
            auto *s = make_stmt(Stmt::foreach);
            s->line = line;
            s->variable = identifier();
            expect_sym("=");
            if (at_sym("{")) {
                ++position;
                auto *list = make(Expr::list);
                for (auto &r : parse_ranges("}")) {
                    auto *range = make(Expr::op);
                    range->text = "range_inclusive";
                    const Expr *end = r.end;
                    if (!end)
                        end = r.start;
                    range->args = {r.start, end};
                    list->args.push_back(range);
                }
                auto *flat = make(Expr::op);
                flat->text = "listflatten";
                flat->args = {list};
                s->list = flat;
            } else {
                auto *first = parse_value();
                if (at_sym("...") || at_sym("-")) {
                    ++position;
                    auto *range = make(Expr::op);
                    range->text = "range_inclusive";
                    range->args = {first, parse_value()};
                    s->list = range;
                } else {
                    s->list = first;
                }
            }
            expect_id("in");
            s->block = parse_block(top);
            return s;
        }
        if (take_id("if")) {
            auto *s = make_stmt(Stmt::conditional);
            s->line = line;
            s->list = parse_value();
            expect_id("then");
            s->block = parse_block(top);
            if (take_id("else"))
                s->other = parse_block(top);
            return s;
        }
        if (take_id("defvar")) {
            auto *s = make_stmt(Stmt::defvar);
            s->line = line;
            s->variable = identifier();
            expect_sym("=");
            s->list = parse_value();
            expect_sym(";");
            return s;
        }
        if (take_id("defset")) {
            auto *s = make_stmt(Stmt::defset);
            s->line = line;
            s->type = parse_type();
            s->variable = identifier();
            expect_sym("=");
            expect_sym("{");
            while (!take_sym("}")) {
                if (peek().kind == Token::eof)
                    fail("unterminated defset");
                if (auto *inner = parse_statement(top))
                    s->block.push_back(inner);
            }
            return s;
        }
        fail("unexpected '" + std::string(peek().text) +
             "' at statement level");
    }

    /* an included file is parsed here (its classes must be known to what
     * follows) and run where the include stands, under that place's lets */
    std::vector<const Stmt *> include(const std::string &name)
    {
        std::vector<fs::path> candidates{path.parent_path() / name};
        for (const auto &dir : db.include_dirs)
            candidates.push_back(dir / name);
        for (const auto &candidate : candidates)
            if (fs::exists(candidate))
                return parse_file(db, candidate);
        if (db.skip_missing_includes)
            return {};
        fail("cannot find include file " + name);
    }

  public:
    Parser(Database &db, const fs::path &path, std::vector<Token> tokens)
        : db(db), path(path), tokens(std::move(tokens))
    {
        file_name = &db.file_names.emplace_back(path.string());
    }

    std::vector<const Stmt *> parse_all()
    {
        std::vector<const Stmt *> all;
        while (peek().kind != Token::eof)
            if (auto *statement = parse_statement(true))
                all.push_back(statement);
        return all;
    }

    static std::vector<const Stmt *> parse_file(Database &db,
                                                const fs::path &path)
    {
        auto canonical = fs::weakly_canonical(path);
        if (!db.active_files.insert(canonical).second)
            throw Error(path.string() + ": recursive include");
        std::ifstream file(path, std::ios::binary);
        if (!file)
            throw Error(path.string() + ": cannot open input");
        auto &source =
            db.sources.emplace_back(std::istreambuf_iterator<char>(file),
                                    std::istreambuf_iterator<char>());
        Parser parser(db, path, tokenize(source, path, db.defines));
        auto statements = parser.parse_all();
        db.active_files.erase(canonical);
        return statements;
    }
};

void Database::read(const fs::path &path)
{
    if (!root)
        root = new_scope(nullptr);
    auto statements = Parser::parse_file(*this, path);
    /* a file's top-level defvars are visible in the file and what it
     * includes, not after it */
    ExecContext context;
    context.scope = new_scope(root);
    context.scope->file_level = true;
    run(statements, context);
}

} // namespace tablegen
