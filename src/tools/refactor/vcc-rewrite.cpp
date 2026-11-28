// vcc-rewrite: the rewrites of doc/PLAN-cxx-style.md that clang-tidy has no
// check for, as clang LibTooling matchers.  A developer tool: it links
// clang (libclang-cpp) and is not part of vcc.
//
//   vcc-rewrite RULE -p DIR [--export-fixes=FILE] [--header-filter=RE] FILE...
//
// Each rule's edits are written as clang-apply-replacements YAML (the
// format of clang-tidy -export-fixes), so bench/refactor.py merges and
// checks them as it does clang-tidy's.  What a rule finds but cannot rewrite
// is printed as "FILE:LINE:COL: note: RULE: why", for hand work.
//
// Rules:
//   conditional-to-if  `return c ? a : b;` and `x = c ? a : b;` (an
//                      expression statement) to if/else; any other use of
//                      ?: is listed.
//   struct-spelling    `struct X` / `union X` / `enum X` naming a type that
//                      is already declared to plain `X`, unless an ordinary
//                      name X hides it (the C `struct stat` / `stat()` case).
//
// Built by src/tools/refactor/build.sh against clang's headers.

#include "clang/AST/ASTContext.h"
#include "clang/AST/ParentMapContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/TypeLoc.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/ASTMatchers/ASTMatchers.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Frontend/CompilerInstance.h"
#include "clang/Frontend/FrontendActions.h"
#include "clang/Lex/Lexer.h"
#include "clang/Lex/MacroInfo.h"
#include "clang/Lex/PPCallbacks.h"
#include "clang/Lex/Preprocessor.h"
#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Core/Replacement.h"
#include "clang/Tooling/ReplacementsYaml.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"
#include "llvm/Support/MemoryBuffer.h"
#include "llvm/Support/Path.h"
#include "llvm/Support/Regex.h"
#include "llvm/Support/YAMLTraits.h"
#include "llvm/Support/raw_ostream.h"

#include <map>
#include <set>
#include <string>

using namespace clang;
using namespace clang::ast_matchers;
namespace tooling = clang::tooling;

static llvm::cl::OptionCategory category("vcc-rewrite");
static llvm::cl::opt<std::string> rule_name(llvm::cl::Positional,
                                            llvm::cl::Required,
                                            llvm::cl::desc("<rule>"),
                                            llvm::cl::cat(category));
static llvm::cl::opt<std::string>
    export_fixes("export-fixes", llvm::cl::desc("YAML file for the edits"),
                 llvm::cl::cat(category));
static llvm::cl::opt<std::string>
    header_filter("header-filter",
                  llvm::cl::desc("edit headers matching this regex too"),
                  llvm::cl::init("^$"), llvm::cl::cat(category));

namespace
{

struct Edits {
    // the edits made in macro bodies, by index into list, with the name
    std::vector<std::pair<size_t, std::string>> macro_names;
    // forward declarations to insert, by file and offset
    std::map<std::pair<std::string, unsigned>, std::set<std::string>> forward;
    // names that a TU also declares as a local or a parameter
    std::set<std::string> local_names;
    std::map<std::string, std::set<std::pair<unsigned, unsigned>>> seen;
    std::vector<tooling::Replacement> list;
    std::string main_file;
    llvm::Regex headers{header_filter};

    bool may_edit(const SourceManager &sm, SourceLocation loc)
    {
        if (loc.isInvalid() || loc.isMacroID())
            return false;
        auto file = sm.getFilename(loc);
        if (file.empty())
            return false;
        if (sm.isInMainFile(loc))
            return true;
        return headers.match(file);
    }

    void add(const SourceManager &sm, CharSourceRange range,
             llvm::StringRef text)
    {
        tooling::Replacement r(sm, range, text);
        auto &s = seen[r.getFilePath().str()];
        if (s.insert({r.getOffset(), r.getLength()}).second)
            list.push_back(r);
    }
};

void note(const SourceManager &sm, SourceLocation loc, llvm::StringRef why)
{
    auto p = sm.getPresumedLoc(sm.getSpellingLoc(loc));
    if (p.isInvalid())
        return;
    llvm::outs() << p.getFilename() << ":" << p.getLine() << ":"
                 << p.getColumn() << ": note: " << rule_name << ": " << why
                 << "\n";
}

std::string text_of(const SourceManager &sm, const LangOptions &lo,
                    SourceRange r)
{
    return Lexer::getSourceText(CharSourceRange::getTokenRange(r), sm, lo)
        .str();
}

// conditional-to-if ------------------------------------------------------

class ConditionalToIf : public MatchFinder::MatchCallback
{
  public:
    explicit ConditionalToIf(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        auto &lo = m.Context->getLangOpts();
        auto *op = m.Nodes.getNodeAs<ConditionalOperator>("op");
        if (!op || !sm.isInMainFile(sm.getExpansionLoc(op->getBeginLoc())) &&
                       !edits.may_edit(sm, op->getBeginLoc()))
            return;
        if (op->getBeginLoc().isMacroID() || op->getEndLoc().isMacroID()) {
            note(sm, op->getBeginLoc(), "in a macro");
            return;
        }
        if (!edits.may_edit(sm, op->getBeginLoc()))
            return;
        std::string c = text_of(sm, lo, op->getCond()->getSourceRange());
        std::string a = text_of(sm, lo, op->getTrueExpr()->getSourceRange());
        std::string b = text_of(sm, lo, op->getFalseExpr()->getSourceRange());
        if (auto *ret = m.Nodes.getNodeAs<ReturnStmt>("return")) {
            std::string out = "if (" + c + ")\n        return " + a +
                              ";\n    return " + b + ";";
            replace_statement(sm, lo, ret->getSourceRange(), out);
            return;
        }
        if (auto *assign = m.Nodes.getNodeAs<BinaryOperator>("assign")) {
            std::string lhs =
                text_of(sm, lo, assign->getLHS()->getSourceRange());
            std::string o = assign->getOpcodeStr().str();
            std::string out = "if (" + c + ")\n        " + lhs + " " + o + " " +
                              a + ";\n    else\n        " + lhs + " " + o +
                              " " + b + ";";
            replace_statement(sm, lo, assign->getSourceRange(), out);
            return;
        }
        note(sm, op->getBeginLoc(), "not a return or an assignment statement");
    }

  private:
    void replace_statement(const SourceManager &sm, const LangOptions &lo,
                           SourceRange r, const std::string &text)
    {
        // up to and including the ';'
        SourceLocation end =
            Lexer::findLocationAfterToken(r.getEnd(), tok::semi, sm, lo, false);
        if (end.isInvalid()) {
            note(sm, r.getBegin(), "no ';' after the statement");
            return;
        }
        edits.add(sm, CharSourceRange::getCharRange(r.getBegin(), end), text);
    }

    Edits &edits;
};

// struct-spelling ---------------------------------------------------------

class StructSpelling : public MatchFinder::MatchCallback
{
  public:
    explicit StructSpelling(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        auto &lo = m.Context->getLangOpts();
        auto *tl = m.Nodes.getNodeAs<TypeLoc>("type");
        if (!tl)
            return;
        auto ttl = tl->getAs<TagTypeLoc>();
        if (ttl.isNull())
            return;
        SourceLocation begin = ttl.getBeginLoc();
        if (!edits.may_edit(sm, begin))
            return;
        // the keyword is the first token of the type's spelling
        Token tok;
        if (Lexer::getRawToken(begin, tok, sm, lo, true))
            return;
        if (!tok.is(tok::raw_identifier))
            return;
        auto kw = tok.getRawIdentifier();
        if (kw != "struct" && kw != "union" && kw != "enum")
            return;
        const TagDecl *decl = ttl.getDecl();
        if (!decl || !decl->getIdentifier() ||
            decl->isThisDeclarationADefinition() &&
                decl->getBeginLoc() == begin)
            return;
        // the type must be declared before this use, or `struct X *p` declares it
        const TagDecl *first = decl->getFirstDecl();
        if (!sm.isBeforeInTranslationUnit(first->getLocation(), begin) ||
            first->getBeginLoc() == begin)
            return;
        if (hidden(decl, m.Context)) {
            note(sm, begin,
                 ("'" + decl->getName() + "' is also an ordinary name").str());
            return;
        }
        // remove the keyword and the blanks after it
        SourceLocation next = Lexer::getLocForEndOfToken(begin, 0, sm, lo);
        const char *p = sm.getCharacterData(next);
        unsigned n = 0;
        while (p[n] == ' ' || p[n] == '\t')
            n++;
        edits.add(
            sm, CharSourceRange::getCharRange(begin, next.getLocWithOffset(n)),
            "");
    }

  private:
    bool hidden(const TagDecl *decl, ASTContext *ctx)
    {
        auto *dc = decl->getDeclContext()->getRedeclContext();
        for (auto *d : dc->lookup(decl->getDeclName()))
            if (!isa<TagDecl>(d) && !isa<TypedefNameDecl>(d))
                return true;
        (void)ctx;
        return false;
    }

    Edits &edits;
};

// redundant-typedef -------------------------------------------------------
// `typedef struct X { ... } X;` to `struct X { ... };` and `typedef struct X
// X;` to `struct X;`: in C++ the tag is a type name already.  (clang-tidy's
// modernize-use-using emits overlapping edits for the first form.)

class RedundantTypedef : public MatchFinder::MatchCallback
{
  public:
    explicit RedundantTypedef(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        auto &lo = m.Context->getLangOpts();
        auto *td = m.Nodes.getNodeAs<TypedefDecl>("typedef");
        if (!td || !edits.may_edit(sm, td->getBeginLoc()) ||
            td->getBeginLoc().isMacroID() || td->getLocation().isMacroID())
            return;
        auto *tt = td->getUnderlyingType()->getAs<TagType>();
        if (!tt)
            return;
        const TagDecl *tag = tt->getDecl();
        // `typedef struct { ... } X;`: the typedef names the type for linkage,
        // so `struct X { ... };` is the same type
        bool anonymous =
            !tag->getIdentifier() && tag->getTypedefNameForAnonDecl() == td;
        if (!anonymous &&
            (!tag->getIdentifier() || tag->getName() != td->getName()))
            return;
        // the name must end the declaration: `} X;`, not `} X, *XP;`
        Token next;
        SourceLocation after =
            Lexer::getLocForEndOfToken(td->getLocation(), 0, sm, lo);
        if (Lexer::getRawToken(after, next, sm, lo, true) ||
            !next.is(tok::semi)) {
            note(sm, td->getLocation(), "more than one declarator");
            return;
        }
        Token first;
        if (Lexer::getRawToken(td->getBeginLoc(), first, sm, lo, true) ||
            !first.is(tok::raw_identifier) ||
            first.getRawIdentifier() != "typedef") {
            note(sm, td->getBeginLoc(), "does not start with 'typedef'");
            return;
        }
        // the definition inside the typedef, or a forward declaration
        const TagDecl *def = tag->getDefinition();
        bool defined_here =
            def &&
            sm.isBeforeInTranslationUnit(td->getBeginLoc(),
                                         def->getBeginLoc()) &&
            sm.isBeforeInTranslationUnit(def->getEndLoc(), td->getLocation());
        // the struct from a macro (VVEC(T) expands to a typedef): nothing to edit
        if (def && (def->getBeginLoc().isMacroID() ||
                    def->getBraceRange().getEnd().isMacroID())) {
            note(sm, td->getLocation(), "the type comes from a macro");
            return;
        }
        if (td->getTypeSourceInfo()->getTypeLoc().getEndLoc().isMacroID()) {
            note(sm, td->getLocation(), "the type comes from a macro");
            return;
        }
        SourceLocation kw_end =
            Lexer::getLocForEndOfToken(td->getBeginLoc(), 0, sm, lo);
        const char *p = sm.getCharacterData(kw_end);
        unsigned n = 0;
        while (p[n] == ' ' || p[n] == '\t')
            n++;
        edits.add(sm,
                  CharSourceRange::getCharRange(td->getBeginLoc(),
                                                kw_end.getLocWithOffset(n)),
                  "");
        if (anonymous) {
            if (!defined_here)
                return;
            // the name after the keyword: `struct X {`
            SourceLocation after_kw =
                Lexer::getLocForEndOfToken(def->getBeginLoc(), 0, sm, lo);
            edits.add(sm, CharSourceRange::getCharRange(after_kw, after_kw),
                      (" " + td->getName()).str());
        }
        // from after the tag (its '}' or its name) through the typedef's name
        SourceLocation tag_end;
        if (defined_here)
            tag_end = Lexer::getLocForEndOfToken(def->getBraceRange().getEnd(),
                                                 0, sm, lo);
        else
            tag_end = Lexer::getLocForEndOfToken(
                td->getTypeSourceInfo()->getTypeLoc().getEndLoc(), 0, sm, lo);
        edits.add(sm, CharSourceRange::getCharRange(tag_end, after), "");
    }

  private:
    Edits &edits;
};

// typedef-to-using --------------------------------------------------------
// `typedef T name;` to `using name = T;`, T being the typedef's own text
// with the name taken out, so `const` and function pointer declarators stay
// as written (clang-tidy's modernize-use-using prints the type again and
// drops a const from `typedef const char *(*f)(...)`).  Left as they are: a
// typedef that defines a struct (redundant-typedef's), several names in
// one typedef, anything from a macro.

class TypedefToUsing : public MatchFinder::MatchCallback
{
  public:
    explicit TypedefToUsing(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        auto &lo = m.Context->getLangOpts();
        auto *td = m.Nodes.getNodeAs<TypedefDecl>("typedef");
        if (!td || td->getBeginLoc().isMacroID() ||
            td->getLocation().isMacroID() || td->getEndLoc().isMacroID() ||
            !edits.may_edit(sm, td->getBeginLoc()))
            return;
        if (!seen.insert(key_of(sm, td->getBeginLoc())).second) {
            note(sm, td->getLocation(), "several names in one typedef");
            shared.insert(key_of(sm, td->getBeginLoc()));
            return;
        }
        if (auto *tt = td->getUnderlyingType()->getAs<TagType>()) {
            const TagDecl *def = tt->getDecl()->getDefinition();
            if (def &&
                sm.isBeforeInTranslationUnit(td->getBeginLoc(),
                                             def->getBeginLoc()) &&
                sm.isBeforeInTranslationUnit(def->getBeginLoc(),
                                             td->getLocation())) {
                note(sm, td->getLocation(), "defines a type");
                return;
            }
        }
        Token first;
        if (Lexer::getRawToken(td->getBeginLoc(), first, sm, lo, true) ||
            !first.is(tok::raw_identifier) ||
            first.getRawIdentifier() != "typedef")
            return;
        SourceLocation after_kw =
            Lexer::getLocForEndOfToken(td->getBeginLoc(), 0, sm, lo);
        SourceLocation end =
            Lexer::getLocForEndOfToken(td->getEndLoc(), 0, sm, lo);
        Token semi;
        if (Lexer::getRawToken(end, semi, sm, lo, true) ||
            !semi.is(tok::semi)) {
            note(sm, td->getLocation(), "not one name before ';'");
            return;
        }
        SourceLocation name = td->getLocation();
        SourceLocation name_end = Lexer::getLocForEndOfToken(name, 0, sm, lo);
        std::string before =
            Lexer::getSourceText(CharSourceRange::getCharRange(after_kw, name),
                                 sm, lo)
                .str();
        std::string after =
            Lexer::getSourceText(CharSourceRange::getCharRange(name_end, end),
                                 sm, lo)
                .str();
        std::string type = llvm::StringRef(before + after).trim().str();
        // `T *name` leaves `T *`; `R (*name)(A)` leaves `R (*)(A)`
        while (type.find("  ") != std::string::npos)
            type.replace(type.find("  "), 2, " ");
        pending.push_back(
            {key_of(sm, td->getBeginLoc()),
             tooling::Replacement(
                 sm, CharSourceRange::getCharRange(td->getBeginLoc(), end),
                 "using " + td->getName().str() + " = " + type)});
    }

    void flush()
    {
        for (auto &p : pending)
            if (!shared.count(p.key)) {
                auto &seen_here = edits.seen[p.r.getFilePath().str()];
                if (seen_here.insert({p.r.getOffset(), p.r.getLength()}).second)
                    edits.list.push_back(p.r);
            }
        pending.clear();
    }

  private:
    static std::string key_of(const SourceManager &sm, SourceLocation loc)
    {
        return sm.getFilename(loc).str() + ":" +
               std::to_string(sm.getFileOffset(loc));
    }
    struct Pending {
        std::string key;
        tooling::Replacement r;
    };
    Edits &edits;
    std::set<std::string> seen, shared;
    std::vector<Pending> pending;
};

// list-decls --------------------------------------------------------------
// Every declaration at namespace scope in src/: "KIND NAME FILE" per line,
// for the rename map of a module (src/tools/refactor/namespace-map.py).

class ListDecls : public MatchFinder::MatchCallback
{
  public:
    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        auto *d = m.Nodes.getNodeAs<NamedDecl>("decl");
        if (!d || !d->getIdentifier() || d->isImplicit())
            return;
        SourceLocation loc = sm.getExpansionLoc(d->getLocation());
        auto file = sm.getFilename(loc);
        if (file.empty())
            return;
        const char *kind = "other";
        if (isa<FunctionDecl>(d))
            kind = "function";
        else if (isa<VarDecl>(d))
            kind = "variable";
        else if (isa<TagDecl>(d))
            kind = "type";
        else if (isa<TypedefNameDecl>(d))
            kind = "typedef";
        else if (isa<EnumConstantDecl>(d))
            kind = "enumerator";
        bool macro = d->getLocation().isMacroID();
        std::string line =
            std::string(kind) + " " + d->getName().str() + " " +
            std::string(llvm::sys::path::convert_to_slash(file)) +
            (macro ? " macro" : "");
        if (printed.insert(line).second)
            llvm::outs() << line << "\n";
    }

  private:
    std::set<std::string> printed;
};

// rename --------------------------------------------------------------------
// --map=FILE: "OLD NEW" per line, NEW maybe qualified (ld::symbol_find).  A
// declaration gets NEW's last component (it is inside the namespace once
// the module is wrapped); a reference, a type use and a name in a macro body
// get NEW in full.  A declaration in a file of another module (a forward
// declaration) is listed: it has to move into the namespace by hand.

static llvm::cl::opt<std::string> module_files(
    "module-files",
    llvm::cl::desc("rename: the files the namespace will wrap (regex)"),
    llvm::cl::init("^$"), llvm::cl::cat(category));
// a file the namespace will wrap; arch/a64/ld/../../../ld/x.h is ld/x.h
static bool in_module_files(llvm::StringRef name)
{
    llvm::SmallString<256> p(name);
    llvm::sys::path::remove_dots(p, true);
    return llvm::Regex(module_files).match(p);
}

static llvm::cl::opt<std::string>
    map_file("map", llvm::cl::desc("rename map: OLD NEW per line"),
             llvm::cl::cat(category));

struct RenameMap {
    std::map<std::string, std::string> names;
    std::set<std::string> prefixes; // what a ## may build a name from
    bool load()
    {
        auto buf = llvm::MemoryBuffer::getFile(map_file);
        if (!buf) {
            llvm::errs() << "vcc-rewrite: " << map_file << ": cannot read\n";
            return false;
        }
        llvm::SmallVector<llvm::StringRef> lines;
        (*buf)->getBuffer().split(lines, '\n', -1, false);
        for (auto l : lines) {
            auto [a, b] = l.trim().split(' ');
            if (!a.empty() && !b.empty())
                names[a.str()] = b.trim().str();
        }
        return true;
    }
    const std::string *find(llvm::StringRef n) const
    {
        auto it = names.find(n.str());
        if (it == names.end())
            return nullptr;
        return &it->second;
    }
};

static std::string last_component(const std::string &q)
{
    auto i = q.rfind("::");
    if (i == std::string::npos)
        return q;
    return q.substr(i + 2);
}

class Rename : public MatchFinder::MatchCallback
{
  public:
    Rename(Edits &e, const RenameMap &m) : edits(e), map(m)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto &sm = *m.SourceManager;
        if (auto *d = m.Nodes.getNodeAs<NamedDecl>("decl")) {
            auto *n = d->getIdentifier() ? map.find(d->getName()) : nullptr;
            if (!n)
                return;
            SourceLocation at = d->getLocation();
            if (!at.isMacroID() &&
                !in_module_files(sm.getFilename(sm.getExpansionLoc(at))) &&
                edits.may_edit(sm, at)) {
                // a declaration outside the module's files stays outside the
                // namespace: a forward declaration moves into one of its own
                auto *tag = dyn_cast<TagDecl>(d);
                auto i = n->rfind("::");
                if (tag && !tag->isThisDeclarationADefinition() &&
                    i != std::string::npos && !tag->getBeginLoc().isMacroID()) {
                    auto &lo = m.Context->getLangOpts();
                    SourceLocation end = Lexer::findLocationAfterToken(
                        tag->getEndLoc(), tok::semi, sm, lo, false);
                    if (end.isValid()) {
                        const char *kw = "struct";
                        if (tag->isUnion())
                            kw = "union";
                        edits.add(sm,
                                  CharSourceRange::getCharRange(
                                      tag->getBeginLoc(), end),
                                  "namespace " + n->substr(0, i) + " { " + kw +
                                      " " + n->substr(i + 2) + "; }");
                        return;
                    }
                }
                if (i != std::string::npos) {
                    note(
                        sm, at,
                        ("'" + d->getName() +
                         "' is declared outside its module: include the header")
                            .str());
                    return;
                }
            }
            name_at(sm, at, last_component(*n), d->getName());
            return;
        }
        if (auto *v = m.Nodes.getNodeAs<VarDecl>("local")) {
            if (v->getIdentifier() && map.find(v->getName()))
                edits.local_names.insert(v->getName().str());
            return;
        }
        if (auto *r = m.Nodes.getNodeAs<DeclRefExpr>("ref")) {
            auto *d = r->getDecl();
            // a local or a parameter of the same name is not the renamed entity
            if (!isa<EnumConstantDecl>(d) &&
                !d->getDeclContext()->getRedeclContext()->isFileContext())
                return;
            auto *n = d->getIdentifier() ? map.find(d->getName()) : nullptr;
            if (n && !r->hasQualifier())
                name_at(sm, r->getLocation(), *n, d->getName());
            return;
        }
        const TypeLoc *tl = m.Nodes.getNodeAs<TypeLoc>("type");
        TypeLoc unqualified;
        if (auto *q = m.Nodes.getNodeAs<QualifiedTypeLoc>("qualified")) {
            // `const T`: the matcher does not reach the T inside
            unqualified = q->getUnqualifiedLoc();
            tl = &unqualified;
        }
        if (tl) {
            const NamedDecl *d = nullptr;
            SourceLocation at;
            if (auto t = tl->getAs<TagTypeLoc>(); !t.isNull()) {
                d = t.getDecl();
                at = t.getNameLoc();
            } else if (auto t = tl->getAs<TypedefTypeLoc>(); !t.isNull()) {
                d = t.getDecl();
                at = t.getNameLoc();
            }
            if (!d || !d->getIdentifier())
                return;
            if (auto *n = map.find(d->getName())) {
                name_at(sm, at, *n, d->getName());
                forward_declare(m, *tl, d, *n);
            }
        }
    }

    // `struct vir_function *f` as the type's first declaration (C allows it in
    // a prototype) cannot become `struct vir::Function *f`: the namespace must
    // declare it first, just before the declaration that holds this use
    void forward_declare(const MatchFinder::MatchResult &m, const TypeLoc &tl,
                         const NamedDecl *d, const std::string &now)
    {
        auto &sm = *m.SourceManager;
        auto *tag = dyn_cast<TagDecl>(d);
        auto i = now.rfind("::");
        if (!tag || i == std::string::npos)
            return;
        SourceLocation use = tl.getBeginLoc();
        const TagDecl *first = tag->getFirstDecl();
        if (use.isMacroID() ||
            sm.isBeforeInTranslationUnit(first->getBeginLoc(), use))
            return;
        // the enclosing declaration at namespace scope
        DynTypedNode node = DynTypedNode::create(tl);
        const Decl *top = nullptr;
        for (int depth = 0; depth < 64; depth++) {
            auto parents = m.Context->getParents(node);
            if (parents.empty())
                break;
            node = parents[0];
            if (auto *dd = node.get<Decl>()) {
                if (dd->getDeclContext() &&
                    dd->getDeclContext()->getRedeclContext()->isFileContext() &&
                    !isa<TranslationUnitDecl>(dd)) {
                    top = dd;
                    break;
                }
            }
        }
        if (!top || top->getBeginLoc().isMacroID() ||
            !edits.may_edit(sm, top->getBeginLoc()))
            return;
        SourceLocation at = sm.getExpansionLoc(top->getBeginLoc());
        const char *kw = "struct";
        if (tag->isUnion())
            kw = "union";
        std::string text = "namespace " + now.substr(0, i) + " { " + kw + " " +
                           now.substr(i + 2) + "; }\n";
        // in a file the namespace will wrap, the plain declaration ends up inside it
        if (in_module_files(sm.getFilename(at)))
            text = std::string(kw) + " " + now.substr(i + 2) + ";\n";
        auto key =
            std::make_pair(sm.getFilename(at).str(), sm.getFileOffset(at));
        edits.forward[key].insert(text);
    }

    // an identifier written in a file (macro arguments included); one inside a
    // macro body is the preprocessor callback's
    void name_at(const SourceManager &sm, SourceLocation loc,
                 const std::string &text, llvm::StringRef old)
    {
        if (loc.isMacroID()) {
            if (!sm.isMacroArgExpansion(loc))
                return;
            loc = sm.getSpellingLoc(loc);
        }
        if (!edits.may_edit(sm, loc))
            return;
        const char *p = sm.getCharacterData(loc);
        if (llvm::StringRef(p, old.size()) != old)
            return;
        edits.add(sm,
                  CharSourceRange::getCharRange(
                      loc, loc.getLocWithOffset(old.size())),
                  text);
    }

  private:
    Edits &edits;
    const RenameMap &map;
};

class RenameMacros : public PPCallbacks
{
  public:
    RenameMacros(Edits &e, const RenameMap &m, SourceManager &s)
        : edits(e), map(m), sm(s)
    {
    }

    void MacroDefined(const Token &name, const MacroDirective *md) override
    {
        auto *mi = md->getMacroInfo();
        if (!edits.may_edit(sm, mi->getDefinitionLoc()))
            return;
        if (auto *n = map.find(name.getIdentifierInfo()->getName()))
            put(name, *n);
        const Token *prev = nullptr;
        for (const Token &t : mi->tokens()) {
            if (t.is(tok::hashhash) && prev && prev->getIdentifierInfo())
                pasted_prefix(*prev);
            if (auto *ii = t.getIdentifierInfo())
                if (auto *n = map.find(ii->getName()))
                    put(t, *n);
            prev = &t;
        }
    }

  private:
    // PREFIX ## x builds a name: when every name of the map that starts with
    // PREFIX only gains one namespace (an enumerator: VIR_OP_ ## x), that
    // namespace goes before PREFIX; otherwise the macro is listed
    void pasted_prefix(const Token &prefix)
    {
        llvm::StringRef p = prefix.getIdentifierInfo()->getName();
        std::string ns;
        bool any = false, same = true;
        for (auto &[old, now] : map.names) {
            if (!llvm::StringRef(old).starts_with(p))
                continue;
            any = true;
            auto i = now.rfind("::");
            if (i == std::string::npos || now.substr(i + 2) != old) {
                same = false;
                break;
            }
            std::string q = now.substr(0, i + 2);
            if (!ns.empty() && ns != q) {
                same = false;
                break;
            }
            ns = q;
        }
        if (!any)
            return;
        if (!same) {
            note(sm, prefix.getLocation(),
                 ("## builds a renamed name from " + p).str());
            return;
        }
        SourceLocation loc = prefix.getLocation();
        if (!loc.isMacroID())
            edits.add(sm, CharSourceRange::getCharRange(loc, loc), ns);
    }

    void put(const Token &t, const std::string &text)
    {
        SourceLocation loc = t.getLocation();
        if (loc.isMacroID())
            return;
        size_t before = edits.list.size();
        edits.add(sm,
                  CharSourceRange::getCharRange(
                      loc, loc.getLocWithOffset(t.getLength())),
                  text);
        if (edits.list.size() > before)
            edits.macro_names.push_back(
                {before, t.getIdentifierInfo()->getName().str()});
    }

    Edits &edits;
    const RenameMap &map;
    SourceManager &sm;
};

class RenameAction : public ASTFrontendAction
{
  public:
    RenameAction(MatchFinder &f, Edits &e, const RenameMap &m)
        : finder(f), edits(e), map(m)
    {
    }
    std::unique_ptr<ASTConsumer> CreateASTConsumer(CompilerInstance &ci,
                                                   StringRef) override
    {
        ci.getPreprocessor().addPPCallbacks(
            std::make_unique<RenameMacros>(edits, map, ci.getSourceManager()));
        return finder.newASTConsumer();
    }

  private:
    MatchFinder &finder;
    Edits &edits;
    const RenameMap &map;
};

struct RenameFactory : public tooling::FrontendActionFactory {
    RenameFactory(MatchFinder &f, Edits &e, const RenameMap &m)
        : finder(f), edits(e), map(m)
    {
    }
    std::unique_ptr<FrontendAction> create() override
    {
        return std::make_unique<RenameAction>(finder, edits, map);
    }
    MatchFinder &finder;
    Edits &edits;
    const RenameMap &map;
};

} // namespace

static int finish(const std::vector<std::string> &sources, Edits &edits,
                  int status)
{
    for (auto &[at, texts] : edits.forward) {
        std::string all;
        for (auto &t : texts)
            all += t;
        edits.list.push_back(tooling::Replacement(at.first, at.second, 0, all));
    }
    // a name in a macro body that a local of the TU also has may mean the
    // local (a macro used inside that function): left as it is, listed
    if (!edits.local_names.empty()) {
        std::set<size_t> drop;
        for (auto &[i, name] : edits.macro_names)
            if (edits.local_names.count(name)) {
                drop.insert(i);
                llvm::outs()
                    << edits.list[i].getFilePath() << ":"
                    << edits.list[i].getOffset() << ": note: " << rule_name
                    << ": '" << name
                    << "' in a macro body is also a local: not renamed\n";
            }
        std::vector<tooling::Replacement> kept;
        for (size_t i = 0; i < edits.list.size(); i++)
            if (!drop.count(i))
                kept.push_back(edits.list[i]);
        edits.list = kept;
    }
    if (!export_fixes.empty()) {
        tooling::TranslationUnitReplacements tu;
        tu.MainSourceFile = sources.empty() ? "" : sources[0];
        tu.Replacements = edits.list;
        std::error_code ec;
        llvm::raw_fd_ostream os(export_fixes, ec);
        if (ec) {
            llvm::errs() << "vcc-rewrite: " << export_fixes << ": "
                         << ec.message() << "\n";
            return 2;
        }
        llvm::yaml::Output yaml(os);
        yaml << tu;
    }
    llvm::errs() << "vcc-rewrite: " << rule_name << ": " << edits.list.size()
                 << " edits\n";
    return status;
}

int main(int argc, const char **argv)
{
    auto parser = tooling::CommonOptionsParser::create(argc, argv, category);
    if (!parser) {
        llvm::errs() << parser.takeError();
        return 2;
    }
    tooling::ClangTool tool(parser->getCompilations(),
                            parser->getSourcePathList());
    Edits edits;
    MatchFinder finder;
    ConditionalToIf cond(edits);
    StructSpelling spell(edits);
    if (rule_name == "conditional-to-if") {
        auto op = conditionalOperator().bind("op");
        finder.addMatcher(returnStmt(hasReturnValue(ignoringParenImpCasts(op)),
                                     hasParent(compoundStmt()))
                              .bind("return"),
                          &cond);
        finder.addMatcher(binaryOperator(isAssignmentOperator(),
                                         hasRHS(ignoringParenImpCasts(op)),
                                         hasParent(compoundStmt()))
                              .bind("assign"),
                          &cond);
        // a return in an unbraced if/else/loop body would become two statements: listed, not rewritten
        auto in_block = hasParent(compoundStmt());
        finder.addMatcher(
            conditionalOperator(
                unless(hasParent(returnStmt(in_block))),
                unless(hasParent(
                    implicitCastExpr(hasParent(returnStmt(in_block))))),
                unless(hasParent(binaryOperator(isAssignmentOperator(),
                                                hasParent(compoundStmt())))),
                unless(hasParent(implicitCastExpr(hasParent(binaryOperator(
                    isAssignmentOperator(), hasParent(compoundStmt())))))))
                .bind("op"),
            &cond);
    } else if (rule_name == "struct-spelling") {
        finder.addMatcher(typeLoc(loc(tagType())).bind("type"), &spell);
    } else if (rule_name == "redundant-typedef") {
        static RedundantTypedef rt(edits);
        finder.addMatcher(typedefDecl().bind("typedef"), &rt);
    } else if (rule_name == "typedef-to-using") {
        static TypedefToUsing tu(edits);
        finder.addMatcher(typedefDecl().bind("typedef"), &tu);
        int status = tool.run(tooling::newFrontendActionFactory(&finder).get());
        tu.flush();
        return finish(parser->getSourcePathList(), edits, status);
    } else if (rule_name == "list-decls") {
        static ListDecls list;
        finder.addMatcher(namedDecl(anyOf(hasDeclContext(translationUnitDecl()),
                                          hasDeclContext(namespaceDecl()),
                                          enumConstantDecl()))
                              .bind("decl"),
                          &list);
    } else if (rule_name == "rename") {
        static RenameMap map;
        if (!map.load())
            return 2;
        static Rename rename(edits, map);
        finder.addMatcher(
            namedDecl(anyOf(functionDecl(), varDecl(hasGlobalStorage()),
                            tagDecl(), typedefNameDecl()),
                      unless(hasParent(declStmt())))
                .bind("decl"),
            &rename);
        finder.addMatcher(declRefExpr().bind("ref"), &rename);
        finder.addMatcher(varDecl(unless(hasGlobalStorage())).bind("local"),
                          &rename);
        finder.addMatcher(parmVarDecl().bind("local"), &rename);
        finder.addMatcher(
            typeLoc(anyOf(loc(tagType()), loc(typedefType()))).bind("type"),
            &rename);
        finder.addMatcher(qualifiedTypeLoc().bind("qualified"), &rename);
        RenameFactory factory(finder, edits, map);
        int status = tool.run(&factory);
        return finish(parser->getSourcePathList(), edits, status);
    } else {
        llvm::errs() << "vcc-rewrite: unknown rule '" << rule_name
                     << "' (conditional-to-if, struct-spelling)\n";
        return 2;
    }
    int status = tool.run(tooling::newFrontendActionFactory(&finder).get());
    return finish(parser->getSourcePathList(), edits, status);
}
