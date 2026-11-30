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
//   index-to-range     `for (T i = 0; i < N; i++)` whose body uses i only as
//                      A[i] to `for (auto &x : vspan(A, N))` (common/span.h),
//                      when the body cannot change A or N (see the rule).
//   span-parameter     `T *p, I n` parameters of a function with internal
//                      linkage to one `vspan_range<T> p`, its calls with it.
//
// Built by src/tools/refactor/build.sh against clang's headers.

#include "clang/AST/ASTContext.h"
#include "clang/AST/ParentMapContext.h"
#include "clang/AST/Decl.h"
#include "clang/AST/RecursiveASTVisitor.h"
#include "clang/AST/TypeLoc.h"
#include "clang/Analysis/Analyses/ExprMutationAnalyzer.h"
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

#include <algorithm>
#include <functional>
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

static llvm::cl::opt<std::string>
    exclude("exclude",
            llvm::cl::desc("a file of paths (one per line, from the top of "
                           "the checkout) never to edit"),
            llvm::cl::cat(category));

namespace
{

// the paths of --exclude, read once
const std::vector<std::string> &excluded()
{
    static std::vector<std::string> paths;
    static bool read = false;
    if (read)
        return paths;
    read = true;
    if (exclude.empty())
        return paths;
    auto buffer = llvm::MemoryBuffer::getFile(exclude);
    if (!buffer) {
        llvm::errs() << "vcc-rewrite: " << exclude << ": cannot read\n";
        exit(2);
    }
    llvm::SmallVector<llvm::StringRef> lines;
    (*buffer)->getBuffer().split(lines, '\n', -1, false);
    for (auto line : lines)
        if (!line.trim().empty())
            paths.push_back(line.trim().str());
    return paths;
}

bool is_excluded(llvm::StringRef file)
{
    // a relative name is from the compile command's directory, the working
    // directory while the tool runs it
    llvm::SmallString<256> path(file);
    llvm::sys::fs::make_absolute(path);
    llvm::sys::path::remove_dots(path, true);
    for (auto &x : excluded())
        if (path.str().ends_with("/" + x) || path.str() == x)
            return true;
    return false;
}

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
        if (file.empty() || is_excluded(file))
            return false;
        if (sm.isInMainFile(loc))
            return true;
        return headers.match(file);
    }

    // insertions at one place, by file and offset: their index in list
    std::map<std::pair<std::string, unsigned>, size_t> inserts;

    void add(const SourceManager &sm, CharSourceRange range,
             llvm::StringRef text)
    {
        tooling::Replacement r(sm, range, text);
        auto &s = seen[r.getFilePath().str()];
        if (r.getLength() == 0) {
            // two insertions at one place (two hoists before one statement): one
            // edit with both texts, unless it is the same text again
            auto key = std::make_pair(r.getFilePath().str(), r.getOffset());
            auto it = inserts.find(key);
            if (it != inserts.end()) {
                auto &old = list[it->second];
                if (!old.getReplacementText().contains(text))
                    old = tooling::Replacement(
                        old.getFilePath(), old.getOffset(), 0,
                        (old.getReplacementText() + text).str());
                return;
            }
            inserts[key] = list.size();
            s.insert({r.getOffset(), 0});
            list.push_back(r);
            return;
        }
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
        // where it is, for the next rule: the parent's kind (and the grandparent's)
        std::string where = "in ";
        auto parents = m.Context->getParents(*op);
        for (int k = 0; k < 2 && !parents.empty(); k++) {
            DynTypedNode p = parents[0];
            while (p.get<ImplicitCastExpr>() || p.get<ParenExpr>()) {
                auto up = m.Context->getParents(p);
                if (up.empty())
                    break;
                p = up[0];
            }
            if (k)
                where += " < ";
            where += p.getNodeKind().asStringRef().str();
            if (auto *b = p.get<BinaryOperator>())
                where += "(" + b->getOpcodeStr().str() + ")";
            parents = m.Context->getParents(p);
        }
        note(sm, op->getBeginLoc(), where);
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

// conditional ----------------------------------------------------------------
// Every conditional operator outside a macro, by where it is:
//   return c ? a : b;      if (c) { return a; } else { return b; }
//   x = c ? a : b;         if (c) { x = a; } else { x = b; }
//   T x = c ? a : b;       T x; if (c) { x = a; } else { x = b; }
//                          (a local, not static, const or a reference, scalar)
//   anything else in a statement of a block, when moving it before the
//   statement changes nothing that is evaluated (no side effects in c, a
//   and b, or none in the rest of the statement):
//                          T v; if (c) { v = a; } else { v = b; } ... v ...
// A nested chain in the false branch becomes else if, one in the true branch
// a nested if.  A statement under an unbraced if, else or case gets braces.
// What is left (a macro, a loop condition, an operand of && or ||, an else
// if's condition, a class type) is listed with the reason.

class Conditional : public MatchFinder::MatchCallback
{
  public:
    explicit Conditional(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto *op = m.Nodes.getNodeAs<ConditionalOperator>("op");
        if (!op)
            return;
        ctx = m.Context;
        sm = m.SourceManager;
        lo = &m.Context->getLangOpts();
        if (op->getBeginLoc().isMacroID() || op->getEndLoc().isMacroID()) {
            if (edits.may_edit(*sm, sm->getSpellingLoc(op->getBeginLoc())))
                note(*sm, op->getBeginLoc(), "in a macro");
            return;
        }
        if (!edits.may_edit(*sm, op->getBeginLoc()))
            return;
        {
            SourceLocation at = op->getBeginLoc();
            if (!done.insert({sm->getFilename(at).str(), sm->getFileOffset(at)})
                     .second)
                return;
        }
        // the outermost operator of a chain only
        const Stmt *child = op;
        DynTypedNode up = parent(DynTypedNode::create(*op), child);
        if (up.get<ConditionalOperator>())
            return;
        // up is the first node above parentheses and implicit casts
        if (auto *ret = up.get<ReturnStmt>()) {
            // the function's return type (not a lambda's: left unconverted)
            QualType target;
            DynTypedNode node = up;
            for (int depth = 0; depth < 300; depth++) {
                auto ps = ctx->getParents(node);
                if (ps.empty() || ps[0].get<LambdaExpr>())
                    break;
                node = ps[0];
                if (auto *fd = node.get<FunctionDecl>()) {
                    target = fd->getReturnType();
                    break;
                }
            }
            statement(
                ret, [&](const std::string &x) { return "return " + x + ";"; },
                op, "", target);
            return;
        }
        if (auto *bo = up.get<BinaryOperator>()) {
            if (bo->isAssignmentOp() &&
                bo->getRHS()->IgnoreParenImpCasts() == op && is_statement(bo)) {
                std::string lhs = text(bo->getLHS()->getSourceRange());
                std::string o = bo->getOpcodeStr().str();
                QualType target = bo->getLHS()->getType();
                if (bo->getOpcode() == BO_ShlAssign ||
                    bo->getOpcode() == BO_ShrAssign)
                    target = QualType(); // a shift count keeps its type
                std::string keep;
                if (bo->getOpcode() == BO_Assign)
                    keep = lhs;
                statement(
                    bo,
                    [&](const std::string &x) {
                        return lhs + " " + o + " " + x + ";";
                    },
                    op, "", target, keep);
                return;
            }
        }
        // c ? e++ : w++; as a statement: the branches are the statements
        if (is_statement(op)) {
            statement(
                op, [&](const std::string &x) { return x + ";"; }, op, "");
            return;
        }
        if (auto *vd = up.get<VarDecl>()) {
            if (declaration(vd, op))
                return;
        }
        hoist(op);
    }

  private:
    using Sink = std::function<std::string(const std::string &)>;

    static const Expr *bare(const Expr *e)
    {
        return e->IgnoreParenImpCasts();
    }

    // the parent of node, above parentheses and implicit casts; child is the
    // last node passed on the way
    DynTypedNode parent(DynTypedNode node, const Stmt *&child)
    {
        for (;;) {
            auto ps = ctx->getParents(node);
            if (ps.empty())
                return DynTypedNode();
            DynTypedNode p = ps[0];
            if (p.get<ParenExpr>() || p.get<ImplicitCastExpr>() ||
                p.get<ExprWithCleanups>() || p.get<ConstantExpr>() ||
                p.get<FullExpr>()) {
                child = p.get<Stmt>();
                node = p;
                continue;
            }
            return p;
        }
    }

    std::string text(SourceRange r)
    {
        std::string t =
            Lexer::getSourceText(CharSourceRange::getTokenRange(r), *sm, *lo)
                .str();
        // a part from a macro expansion has no text of its own here
        if (llvm::StringRef(t).trim().empty())
            failed = true;
        return t;
    }

    // the type as the code would write it: size_t, not glibc's __size_t
    QualType written(QualType t)
    {
        t = t.getUnqualifiedType();

        // glibc's __size_t, clang's predefined __size_t: one step of sugar at a time
        PrintingPolicy pp(*lo);
        for (int k = 0;
             k < 8 && llvm::StringRef(t.getAsString(pp)).starts_with("__");
             k++) {
            QualType next =
                t.getSingleStepDesugaredType(*ctx).getUnqualifiedType();
            if (next == t)
                break;
            t = next;
        }
        return t;
    }

    // a declaration of name (or the type alone): printed round the name, so a
    // function pointer is void (*fn)(void *)
    std::string spelled(QualType t, const std::string &name = "")
    {
        PrintingPolicy pp(*lo);
        pp.SuppressTagKeyword = true;
        // clang's predefined __size_t and __ptrdiff_t: the standard names
        std::string plain_text = t.getUnqualifiedType().getAsString(pp);
        llvm::StringRef plain = plain_text;
        if (plain == "__size_t" || plain == "__ptrdiff_t") {
            std::string out = plain.drop_front(2).str();
            if (!name.empty())
                out += " " + name;
            return out;
        }
        std::string out;
        llvm::raw_string_ostream os(out);
        written(t).print(os, pp, name);
        return out;
    }

    // a value of another type than target: the conversion the operator made
    // implicitly, written out (a plain x = value would warn where it narrows)
    std::string value(const Expr *e, QualType target)
    {
        std::string v = text(e->getSourceRange());
        const Expr *b = bare(e);
        if (target.isNull() || isa<IntegerLiteral>(b) ||
            isa<CharacterLiteral>(b) || isa<FloatingLiteral>(b) ||
            isa<CXXBoolLiteralExpr>(b) || isa<CXXNullPtrLiteralExpr>(b) ||
            isa<GNUNullExpr>(b))
            return v;
        if (auto *r = dyn_cast<DeclRefExpr>(b);
            r && isa<EnumConstantDecl>(r->getDecl()))
            return v;
        QualType from = b->getType().getCanonicalType().getUnqualifiedType();
        QualType to = target.getCanonicalType().getUnqualifiedType();
        if (from == to || !from->isArithmeticType() || !to->isArithmeticType())
            return v;
        // a widening of the same signedness never warns
        if (from->isIntegerType() && to->isIntegerType() &&
            ctx->getTypeSize(from) <= ctx->getTypeSize(to) &&
            from->isSignedIntegerType() == to->isSignedIntegerType())
            return v;
        return "static_cast<" + spelled(target) + ">(" + v + ")";
    }

    // the if/else for e, each value through sink, converted to target
    std::string chain(const Expr *e, const Sink &sink,
                      QualType target = QualType(),
                      const std::string &keep = "")
    {
        // a value equal to keep (x = c ? y : x) is no statement: no else
        auto *c = dyn_cast<ConditionalOperator>(bare(e));
        if (!c)
            return sink(value(e, target));
        std::string cond = text(c->getCond()->getSourceRange());
        bool keep_true = !keep.empty() &&
                         !isa<ConditionalOperator>(bare(c->getTrueExpr())) &&
                         text(c->getTrueExpr()->getSourceRange()) == keep;
        bool keep_false = !keep.empty() &&
                          !isa<ConditionalOperator>(bare(c->getFalseExpr())) &&
                          text(c->getFalseExpr()->getSourceRange()) == keep;
        if (keep_true)
            return "if (!(" + cond + ")) {\n" +
                   chain(c->getFalseExpr(), sink, target, keep) + "\n}";
        std::string out = "if (" + cond + ") {\n" +
                          chain(c->getTrueExpr(), sink, target, keep) + "\n}";
        if (keep_false)
            return out;
        out += " else ";
        if (isa<ConditionalOperator>(bare(c->getFalseExpr())))
            return out + chain(c->getFalseExpr(), sink, target, keep);
        return out + "{\n" + chain(c->getFalseExpr(), sink, target, keep) +
               "\n}";
    }

    bool is_statement(const Stmt *s)
    {
        auto ps = ctx->getParents(*s);
        return !ps.empty() &&
               (ps[0].get<CompoundStmt>() || ps[0].get<IfStmt>() ||
                ps[0].get<SwitchCase>() || ps[0].get<WhileStmt>() ||
                ps[0].get<ForStmt>() || ps[0].get<CXXForRangeStmt>() ||
                ps[0].get<DoStmt>());
    }

    // a statement's place: in a block, or the body of an if, else, case or loop
    // (then the rewrite goes in braces).  False for a condition.
    bool place(const Stmt *s, bool &braces)
    {
        auto ps = ctx->getParents(*s);
        if (ps.empty())
            return false;
        braces = false;
        if (ps[0].get<CompoundStmt>())
            return true;
        if (auto *i = ps[0].get<IfStmt>()) {
            braces = true;
            return i->getThen() == s || i->getElse() == s;
        }
        if (auto *c = ps[0].get<SwitchCase>()) {
            braces = true;
            return c->getSubStmt() == s;
        }
        if (auto *w = ps[0].get<WhileStmt>()) {
            braces = true;
            return w->getBody() == s;
        }
        if (auto *f = ps[0].get<ForStmt>()) {
            braces = true;
            return f->getBody() == s;
        }
        if (auto *r = ps[0].get<CXXForRangeStmt>()) {
            braces = true;
            return r->getBody() == s;
        }
        if (auto *d = ps[0].get<DoStmt>()) {
            braces = true;
            return d->getBody() == s;
        }
        return false;
    }

    SourceLocation end_of(const Stmt *s)
    {
        // these end at their last token: a '}' or, for a declaration, the ';'
        if (isa<IfStmt>(s) || isa<CompoundStmt>(s) || isa<SwitchStmt>(s) ||
            isa<WhileStmt>(s) || isa<ForStmt>(s) || isa<CXXForRangeStmt>(s) ||
            isa<DeclStmt>(s)) {
            SourceLocation end =
                Lexer::getLocForEndOfToken(s->getEndLoc(), 0, *sm, *lo);
            // a body that is not a block ends at its own ';', after the last token
            Token next;
            if (!isa<DeclStmt>(s) &&
                !Lexer::getRawToken(end, next, *sm, *lo, true) &&
                next.is(tok::semi))
                end =
                    Lexer::getLocForEndOfToken(next.getLocation(), 0, *sm, *lo);
            return end;
        }
        return Lexer::findLocationAfterToken(s->getEndLoc(), tok::semi, *sm,
                                             *lo, false);
    }

    void statement(const Stmt *s, const Sink &sink,
                   const ConditionalOperator *op, const std::string &before,
                   QualType target = QualType(), const std::string &keep = "")
    {
        bool braces;
        if (!place(s, braces)) {
            note(*sm, op->getBeginLoc(),
                 "the statement is not in a block or a body");
            return;
        }
        SourceLocation end = end_of(s);
        if (end.isInvalid() || s->getBeginLoc().isMacroID()) {
            note(*sm, op->getBeginLoc(), "the statement's end is in a macro");
            return;
        }
        failed = false;
        std::string out = before + chain(op, sink, target, keep);
        if (failed) {
            note(*sm, op->getBeginLoc(), "a part comes from a macro expansion");
            return;
        }
        if (braces)
            out = "{\n" + out + "\n}";
        edits.add(*sm, CharSourceRange::getCharRange(s->getBeginLoc(), end),
                  out);
    }

    bool scalar(QualType t)
    {
        return t->isScalarType() && !t->isMemberPointerType();
    }

    bool declaration(const VarDecl *vd, const ConditionalOperator *op)
    {
        if (bare(vd->getInit()) != op)
            return false;
        auto ps = ctx->getParents(*vd);
        const DeclStmt *ds = nullptr;
        if (!ps.empty())
            ds = ps[0].get<DeclStmt>();
        if (!ds || !ds->isSingleDecl() || !vd->isLocalVarDecl() ||
            vd->isStaticLocal() || vd->getType().isConstQualified() ||
            vd->getType()->isReferenceType() || !scalar(vd->getType()) ||
            vd->getType()->getContainedAutoType() ||
            vd->getLocation().isMacroID()) {
            return false; // hoist() lists it or rewrites the initializer's place
        }
        // `T x = ...`: the text up to the name's end, then `;`
        SourceLocation name_end =
            Lexer::getLocForEndOfToken(vd->getLocation(), 0, *sm, *lo);
        Token eq;
        if (Lexer::getRawToken(name_end, eq, *sm, *lo, true) ||
            !eq.is(tok::equal))
            return false;
        std::string decl =
            Lexer::getSourceText(
                CharSourceRange::getCharRange(ds->getBeginLoc(), name_end), *sm,
                *lo)
                .str() +
            ";\n";
        std::string name = vd->getName().str();
        statement(
            ds, [&](const std::string &x) { return name + " = " + x + ";"; },
            op, decl, vd->getType());
        return true;
    }

    // the statement that holds e, and whether the way up is safe for a hoist
    const Stmt *holder(const ConditionalOperator *op, std::string &why,
                       bool &others_have_effects)
    {
        DynTypedNode node = DynTypedNode::create(*op);
        const Stmt *path = op;
        others_have_effects = false;
        for (int depth = 0; depth < 200; depth++) {
            auto ps = ctx->getParents(node);
            if (ps.empty())
                break;
            DynTypedNode p = ps[0];
            if (auto *b = p.get<BinaryOperator>()) {
                if (b->isLogicalOp() || b->getOpcode() == BO_Comma) {
                    why = "an operand of &&, || or ,";
                    return nullptr;
                }
            }
            if (p.get<ConditionalOperator>() ||
                p.get<BinaryConditionalOperator>()) {
                why = "inside another conditional operator";
                return nullptr;
            }
            if (p.get<LambdaExpr>() || p.get<StmtExpr>()) {
                why = "inside a lambda or a statement expression";
                return nullptr;
            }
            if (auto *e = p.get<Expr>()) {
                for (const Stmt *c : e->children())
                    if (c && c != path)
                        if (auto *ce = dyn_cast<Expr>(c);
                            ce && ce->HasSideEffects(*ctx))
                            others_have_effects = true;
                path = e;
                node = p;
                continue;
            }
            if (auto *vd = p.get<VarDecl>()) {
                auto vs = ctx->getParents(*vd);
                if (vs.empty() || !vs[0].get<DeclStmt>()) {
                    why = "not in a statement";
                    return nullptr;
                }
                if (vd->isStaticLocal() || !vd->isLocalVarDecl()) {
                    why = "a static or global initializer";
                    return nullptr;
                }
                return vs[0].get<DeclStmt>();
            }
            if (auto *i = p.get<IfStmt>()) {
                if (i->getCond() != path) {
                    why = "not in a statement";
                    return nullptr;
                }
                auto is = ctx->getParents(*i);
                if (!is.empty() && is[0].get<IfStmt>() &&
                    is[0].get<IfStmt>()->getElse() == i) {
                    why = "the condition of an else if";
                    return nullptr;
                }
                return i;
            }
            if (auto *sw = p.get<SwitchStmt>()) {
                if (sw->getCond() == path)
                    return sw;
            }
            if (p.get<WhileStmt>() || p.get<ForStmt>() || p.get<DoStmt>()) {
                why = "a loop's condition or increment";
                return nullptr;
            }
            // a range-for's body is a statement place; anything else of it
            // (the range, the loop variable) is evaluated by the loop
            if (auto *r = p.get<CXXForRangeStmt>(); r && r->getBody() != path) {
                why = "a range-for's range or loop variable";
                return nullptr;
            }
            if (auto *st = p.get<Stmt>()) {
                if (isa<ReturnStmt>(st) || isa<CompoundStmt>(st) ||
                    isa<SwitchCase>(st))
                    if (isa<CompoundStmt>(st) || isa<SwitchCase>(st))
                        return path;
                return st;
            }
            why = "not in a statement";
            return nullptr;
        }
        why = "not in a statement";
        return nullptr;
    }

    // a name for the value: the parameter it is passed to, else "selected";
    // not one the function already uses
    std::string temporary(const ConditionalOperator *op, const Stmt *s)
    {
        std::string base = "selected";
        const Stmt *child = op;
        DynTypedNode up = parent(DynTypedNode::create(*op), child);
        if (auto *call = up.get<CallExpr>())
            if (auto *fd = call->getDirectCallee())
                for (unsigned k = 0;
                     k < call->getNumArgs() && k < fd->getNumParams(); k++)
                    if (call->getArg(k)->IgnoreParenImpCasts() == op &&
                        fd->getParamDecl(k)->getIdentifier())
                        base = fd->getParamDecl(k)->getName().str();
        // the enclosing function's text
        DynTypedNode node = DynTypedNode::create(*s);
        std::string body, function_key;
        for (int depth = 0; depth < 200; depth++) {
            auto ps = ctx->getParents(node);
            if (ps.empty())
                break;
            if (auto *fd = ps[0].get<FunctionDecl>()) {
                body = text(fd->getSourceRange());
                SourceLocation at = sm->getExpansionLoc(fd->getBeginLoc());
                function_key = sm->getFilename(at).str() + ":" +
                               std::to_string(sm->getFileOffset(at));
                break;
            }
            node = ps[0];
        }
        // the names taken in this function only, so every TU that sees the
        // function (a header's) chooses the same names
        auto &taken = reserved[function_key];
        // a short name (off, in, set) may be a macro of another file of the unity TU
        if (base.size() < 4 || ctx->Idents.get(base).hasMacroDefinition())
            base = "selected";
        std::string name = base;
        for (int k = 2;
             llvm::Regex("(^|[^A-Za-z0-9_])" + name + "([^A-Za-z0-9_]|$)")
                 .match(body) ||
             taken.count(name);
             k++)
            name = base + "_" + std::to_string(k);
        taken.insert(name);
        return name;
    }

    // the type the value is converted to where it is used (an implicit
    // conversion round it, or the variable it initializes): the local gets
    // that type, so the use converts nothing
    QualType converted_type(const ConditionalOperator *op)
    {
        DynTypedNode node = DynTypedNode::create(*op);
        for (int depth = 0; depth < 8; depth++) {
            auto ps = ctx->getParents(node);
            if (ps.empty())
                break;
            DynTypedNode p = ps[0];
            if (auto *ic = p.get<ImplicitCastExpr>()) {
                if (ic->getCastKind() != CK_NoOp &&
                    ic->getCastKind() != CK_LValueToRValue)
                    return ic->getType();
                node = p;
                continue;
            }
            if (p.get<ParenExpr>()) {
                node = p;
                continue;
            }
            if (auto *vd = p.get<VarDecl>())
                return vd->getType().getUnqualifiedType();
            break;
        }
        return op->getType();
    }

    // a name declared by s itself (char c = x, d = c ? y : z;)
    static bool uses_own_declaration(const Stmt *e, const Stmt *s)
    {
        auto *ds = dyn_cast<DeclStmt>(s);
        if (!ds)
            return false;
        std::set<const Decl *> own(ds->decl_begin(), ds->decl_end());
        std::function<bool(const Stmt *)> walk = [&](const Stmt *x) {
            if (!x)
                return false;
            if (auto *r = dyn_cast<DeclRefExpr>(x);
                r && own.count(r->getDecl()))
                return true;
            for (const Stmt *c : x->children())
                if (walk(c))
                    return true;
            return false;
        };
        return walk(e);
    }

    void hoist(const ConditionalOperator *op)
    {
        std::string why;
        bool others;
        const Stmt *s = holder(op, why, others);
        if (!s) {
            note(*sm, op->getBeginLoc(), why);
            return;
        }
        bool effects = op->getCond()->HasSideEffects(*ctx) ||
                       op->getTrueExpr()->HasSideEffects(*ctx) ||
                       op->getFalseExpr()->HasSideEffects(*ctx);
        // moving the operator before the statement must not change the order of
        // anything: no side effects in it (a call may change what the rest
        // reads) and none in the rest of the statement
        if (auto *ds = dyn_cast<DeclStmt>(s); ds && !ds->isSingleDecl()) {
            note(*sm, op->getBeginLoc(),
                 "a declaration with several declarators");
            return;
        }
        if (auto *is = dyn_cast<IfStmt>(s);
            is && (is->getInit() || is->getConditionVariable())) {
            note(*sm, op->getBeginLoc(), "an if with an initializer");
            return;
        }
        if (effects || others) {
            note(*sm, op->getBeginLoc(),
                 "moving it would reorder side effects");
            return;
        }
        // c ? K1 : K2 inside an expression: clang proves the result fits a
        // narrower destination only while it sees both constants
        {
            const Stmt *child = op;
            DynTypedNode up = parent(DynTypedNode::create(*op), child);
            // an operand of arithmetic or bitwise operators: a local would lose the
            // range clang proves for the expression (narrowing, sign warnings)
            auto *bo = up.get<BinaryOperator>();
            if ((bo && !bo->isAssignmentOp() && !bo->isComparisonOp()) ||
                up.get<UnaryOperator>()) {
                note(*sm, op->getBeginLoc(),
                     "an operand of an arithmetic or bitwise expression");
                return;
            }
        }
        {
            const Stmt *child = op;
            DynTypedNode up = parent(DynTypedNode::create(*op), child);
            // {c ? a : b}: the field's type decides the conversion, and the two
            // forms of the list do not both show it
            if (up.get<InitListExpr>()) {
                note(*sm, op->getBeginLoc(), "in a braced initializer list");
                return;
            }
            // a format string must stay where clang checks it
            if (auto *call = up.get<CallExpr>())
                if (auto *fd = call->getDirectCallee())
                    for (auto *fa : fd->specific_attrs<FormatAttr>()) {
                        unsigned at =
                            static_cast<unsigned>(fa->getFormatIdx()) - 1;
                        if (isa<CXXMethodDecl>(fd) && at > 0)
                            at--;
                        if (at < call->getNumArgs() &&
                            call->getArg(at)->IgnoreParenImpCasts() == op) {
                            note(*sm, op->getBeginLoc(), "a format string");
                            return;
                        }
                    }
        }
        if (uses_own_declaration(op, s)) {
            note(*sm, op->getBeginLoc(), "uses a name the statement declares");
            return;
        }
        QualType t = converted_type(op);
        if (auto *et = t->getAs<EnumType>();
            et && !et->getDecl()->getIdentifier())
            t = et->getDecl()
                    ->getIntegerType(); // an unnamed enum has no name to declare a local with
        if (!scalar(t)) {
            note(*sm, op->getBeginLoc(), "not a scalar type");
            return;
        }
        bool braces;
        if (!place(s, braces)) {
            note(*sm, op->getBeginLoc(),
                 "the statement is not in a block or a body");
            return;
        }
        if (s->getBeginLoc().isMacroID()) {
            note(*sm, op->getBeginLoc(), "the statement starts in a macro");
            return;
        }
        std::string name = temporary(op, s);
        failed = false;
        std::string before =
            spelled(t, name) + ";\n" +
            chain(
                op,
                [&](const std::string &x) { return name + " = " + x + ";"; },
                t) +
            "\n";
        if (failed) {
            note(*sm, op->getBeginLoc(), "a part comes from a macro expansion");
            return;
        }
        // the operator, with the parentheses written round it
        SourceRange r = op->getSourceRange();
        auto ps = ctx->getParents(*op);
        if (!ps.empty())
            if (auto *pe = ps[0].get<ParenExpr>())
                r = pe->getSourceRange();
        if (braces) {
            SourceLocation end = end_of(s);
            if (end.isInvalid()) {
                note(*sm, op->getBeginLoc(),
                     "the statement's end is in a macro");
                return;
            }
            // the statement's text with the operator replaced, in braces
            std::string whole =
                Lexer::getSourceText(
                    CharSourceRange::getCharRange(s->getBeginLoc(), end), *sm,
                    *lo)
                    .str();
            unsigned from = sm->getFileOffset(r.getBegin()) -
                            sm->getFileOffset(s->getBeginLoc());
            unsigned to = sm->getFileOffset(Lexer::getLocForEndOfToken(
                              r.getEnd(), 0, *sm, *lo)) -
                          sm->getFileOffset(s->getBeginLoc());
            whole = whole.substr(0, from) + name + whole.substr(to);
            edits.add(*sm, CharSourceRange::getCharRange(s->getBeginLoc(), end),
                      "{\n" + before + whole + "\n}");
            return;
        }
        edits.add(
            *sm,
            CharSourceRange::getCharRange(s->getBeginLoc(), s->getBeginLoc()),
            before);
        edits.add(*sm, CharSourceRange::getTokenRange(r), name);
    }

    Edits &edits;
    ASTContext *ctx = nullptr;
    SourceManager *sm = nullptr;
    const LangOptions *lo = nullptr;
    std::map<std::string, std::set<std::string>> reserved; // by function
    std::set<std::pair<std::string, unsigned>> done;
    bool failed =
        false; // a part's text could not be read: the rewrite is not made // operators seen (InitListExpr has two forms)
};

// named-casts --------------------------------------------------------------
// A C cast (T)x to the named cast it is: static_cast for arithmetic, enum and
// void * conversions, reinterpret_cast between an integer and a pointer or
// unrelated pointer types, const_cast for one that only removes const or
// volatile.  One that needs two (reinterpret and const) is listed; (void)x
// stays.  The operand is its own text; casts inside it are rendered the same
// way, so nested casts give one edit for the outermost.  (clang-tidy's
// google-readability-casting writes reinterpret_cast where const is dropped
// too, and breaks the parentheses of nested casts.)

class NamedCasts : public MatchFinder::MatchCallback
{
  public:
    explicit NamedCasts(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        auto *c = m.Nodes.getNodeAs<CStyleCastExpr>("cast");
        if (!c)
            return;
        sm = m.SourceManager;
        lo = &m.Context->getLangOpts();
        if (c->getBeginLoc().isMacroID() || c->getEndLoc().isMacroID() ||
            c->getRParenLoc().isMacroID()) {
            if (edits.may_edit(*sm, sm->getSpellingLoc(c->getBeginLoc())))
                note(*sm, c->getBeginLoc(), "in a macro");
            return;
        }
        if (!edits.may_edit(*sm, c->getBeginLoc()))
            return;
        FileID f = sm->getFileID(c->getBeginLoc());
        unsigned b = sm->getFileOffset(c->getBeginLoc());
        unsigned e = sm->getFileOffset(
            Lexer::getLocForEndOfToken(c->getEndLoc(), 0, *sm, *lo));
        Item it{b, e, sm->getFileOffset(c->getRParenLoc()) + 1, ""};
        ctx = m.Context;
        middle.clear();
        inner = nullptr;
        const char *kind = kind_of(c, it.why);
        it.inner = inner;
        it.middle = middle;
        if (!kind) {
            note(*sm, c->getBeginLoc(), it.why);
            return;
        }
        it.kind = kind;
        it.type =
            Lexer::getSourceText(
                CharSourceRange::getCharRange(
                    c->getLParenLoc().getLocWithOffset(1), c->getRParenLoc()),
                *sm, *lo)
                .trim()
                .str();
        auto &list = casts[f];
        for (auto &x : list)
            if (x.begin == it.begin && x.end == it.end)
                return;
        list.push_back(it);
        files[f] = sm;
    }

    void onEndOfTranslationUnit() override
    {
        for (auto &[f, list] : casts) {
            SourceManager &s = *files[f];
            llvm::StringRef buf = s.getBufferData(f);
            std::sort(list.begin(), list.end(),
                      [](const Item &a, const Item &b) {
                          return a.begin < b.begin ||
                                 (a.begin == b.begin && a.end > b.end);
                      });
            // the outermost casts, each rendered with the casts inside it
            size_t i = 0;
            while (i < list.size()) {
                size_t next = i;
                std::string text = render(buf, list, i, next);
                SourceLocation at =
                    s.getLocForStartOfFile(f).getLocWithOffset(list[i].begin);
                edits.add(
                    s,
                    CharSourceRange::getCharRange(
                        at, at.getLocWithOffset(list[i].end - list[i].begin)),
                    text);
                i = next;
            }
        }
        casts.clear();
        files.clear();
    }

  private:
    struct Item {
        unsigned begin, end, operand; // the cast, and where its operand starts
        std::string why;
        const char *kind = nullptr;
        std::string type;
        const char *inner =
            nullptr; // a two-step cast: kind<type>(inner<middle>(x))
        std::string middle;
    };

    // list[i] rendered; next is the first item after it
    std::string render(llvm::StringRef buf, const std::vector<Item> &list,
                       size_t i, size_t &next)
    {
        const Item &it = list[i];
        std::string operand;
        unsigned at = it.operand;
        size_t j = i + 1;
        while (j < list.size() && list[j].begin < it.end) {
            operand += buf.substr(at, list[j].begin - at).str();
            size_t after = j;
            operand += render(buf, list, j, after);
            at = list[j].end;
            j = after;
        }
        operand += buf.substr(at, it.end - at).str();
        next = j;
        llvm::StringRef o = llvm::StringRef(operand).trim();
        // (T)(x): the parentheses become the cast's
        if (o.starts_with("(") && o.ends_with(")") &&
            balanced(o.drop_front().drop_back()))
            o = o.drop_front().drop_back();
        if (it.inner)
            return std::string(it.kind) + "<" + it.type + ">(" + it.inner +
                   "<" + it.middle + ">(" + o.str() + "))";
        return std::string(it.kind) + "<" + it.type + ">(" + o.str() + ")";
    }

    static bool balanced(llvm::StringRef s)
    {
        int depth = 0;
        for (char c : s) {
            if (c == '(')
                depth++;
            else if (c == ')' && --depth < 0)
                return false;
        }
        return depth == 0;
    }

    const char *kind_of(const CStyleCastExpr *c, std::string &why)
    {
        QualType to = c->getType(),
                 from = c->getSubExpr()->IgnoreParenImpCasts()->getType();
        if (to->isVoidType()) {
            why = "(void)x stays";
            return nullptr;
        }
        if (to->isReferenceType() || to->isRecordType() ||
            from->isRecordType()) {
            why = "a class or reference type";
            return nullptr;
        }
        bool from_ptr = from->isPointerType() || from->isArrayType() ||
                        from->isFunctionType();
        if (from->isArrayType())
            from = QualType(from->getPointeeOrArrayElementType(), 0);
        if (to->isPointerType() && from_ptr) {
            QualType tp = to->getPointeeType(), fp = from;
            if (from->isPointerType())
                fp = from->getPointeeType();
            bool drops =
                (fp.isConstQualified() && !tp.isConstQualified()) ||
                (fp.isVolatileQualified() && !tp.isVolatileQualified());
            bool same = fp.getUnqualifiedType().getCanonicalType() ==
                        tp.getUnqualifiedType().getCanonicalType();
            if (same && drops)
                return "const_cast";
            if (same)
                return "static_cast";
            if (drops) {
                // two steps: change the type keeping the qualifiers, then drop them
                QualType kept =
                    tp.withFastQualifiers(fp.getLocalFastQualifiers());
                PrintingPolicy pp(*lo);
                pp.SuppressTagKeyword = true;
                middle = ctx->getPointerType(kept).getAsString(pp);
                inner = "reinterpret_cast";
                if (tp->isVoidType() || fp->isVoidType())
                    inner = "static_cast";
                else
                    note(*sm, c->getBeginLoc(),
                         "pointer punning (reinterpret_cast kept, "
                         "PLAN-cxx-style C7)");
                return "const_cast";
            }
            if (tp->isVoidType() || fp->isVoidType())
                return "static_cast";
            // written as it is, and counted: pointer punning is C7's to remove
            note(*sm, c->getBeginLoc(),
                 "pointer punning (reinterpret_cast kept, PLAN-cxx-style C7)");
            return "reinterpret_cast";
        }
        if ((to->isPointerType() && from->isIntegerType()) ||
            (to->isIntegerType() && from_ptr))
            return "reinterpret_cast";
        if (to->isPointerType() || from_ptr) {
            why = std::string("a pointer conversion of another kind: ") +
                  from->getTypeClassName() + " to " + to->getTypeClassName();
            return nullptr;
        }
        if ((to->isArithmeticType() || to->isEnumeralType()) &&
            (from->isArithmeticType() || from->isEnumeralType()))
            return "static_cast";
        // a vector to a vector (or scalar) of the same size is a bitcast
        // a vector bitcast: no named cast says it without a builtin; the
        // target's intrinsic (vreinterpretq_*) or one vector type is the fix
        if (to->isVectorType() || from->isVectorType()) {
            why = "a vector bitcast: use the target's intrinsic or one vector "
                  "type";
            return nullptr;
        }
        why = std::string("a conversion of another kind: ") +
              from->getTypeClassName() + " to " + to->getTypeClassName();
        return nullptr;
    }

    Edits &edits;
    SourceManager *sm = nullptr;
    const LangOptions *lo = nullptr;
    ASTContext *ctx = nullptr;
    std::string middle;
    const char *inner = nullptr;
    std::map<FileID, std::vector<Item>> casts;
    std::map<FileID, SourceManager *> files;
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
        // `struct {` or `struct X {` defines the type: the keyword stays
        {
            Token after;
            SourceLocation at = Lexer::getLocForEndOfToken(begin, 0, sm, lo);
            if (!Lexer::getRawToken(at, after, sm, lo, true)) {
                if (after.is(tok::l_brace))
                    return;
                if (after.is(tok::raw_identifier)) {
                    Token third;
                    SourceLocation at2 = Lexer::getLocForEndOfToken(
                        after.getLocation(), 0, sm, lo);
                    if (!Lexer::getRawToken(at2, third, sm, lo, true) &&
                        (third.is(tok::l_brace) || third.is(tok::colon)))
                        return;
                }
            }
        }
        const TagDecl *decl = ttl.getDecl();
        if (!decl || !decl->getIdentifier() ||
            decl->isThisDeclarationADefinition() &&
                decl->getBeginLoc() == begin)
            return;
        // the type must be declared before this use, or `struct X *p` declares it
        const TagDecl *first = decl->getFirstDecl();
        if (!sm.isBeforeInTranslationUnit(first->getLocation(), begin) ||
            first->getBeginLoc() == begin) {
            veto(sm, begin); // here this use declares the type
            return;
        }
        if (hidden(decl, m.Context) || local_named(m, *tl, decl->getName()) ||
            scope_named(m, *tl, decl->getName())) {
            note(sm, begin,
                 ("'" + decl->getName() + "' is also an ordinary name").str());
            veto(sm, begin);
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
    // another TU may see this header differently (include order, macros):
    // an edit applies only where no TU had to keep the keyword
    void veto(const SourceManager &sm, SourceLocation at)
    {
        if (at.isMacroID())
            return;
        llvm::outs() << "VETO " << sm.getFilename(at) << " "
                     << sm.getFileOffset(at) << "\n";
    }

    // a local or a parameter of the name in the enclosing function hides the type there
    bool local_named(const MatchFinder::MatchResult &m, const TypeLoc &tl,
                     llvm::StringRef name)
    {
        DynTypedNode node = DynTypedNode::create(tl);
        for (int depth = 0; depth < 300; depth++) {
            auto ps = m.Context->getParents(node);
            if (ps.empty())
                return false;
            node = ps[0];
            if (auto *fd = node.get<FunctionDecl>()) {
                for (auto *p : fd->parameters())
                    if (p->getIdentifier() && p->getName() == name)
                        return true;
                if (!fd->hasBody())
                    return false;
                return has_local(fd->getBody(), name);
            }
        }
        return false;
    }

    // an ordinary name in an enclosing scope of the use (a member function
    // node() in the class of a method that uses struct node)
    bool scope_named(const MatchFinder::MatchResult &m, const TypeLoc &tl,
                     llvm::StringRef name)
    {
        DynTypedNode node = DynTypedNode::create(tl);
        const DeclContext *dc = nullptr;
        for (int depth = 0; depth < 300 && !dc; depth++) {
            auto ps = m.Context->getParents(node);
            if (ps.empty())
                break;
            node = ps[0];
            if (auto *d = node.get<Decl>()) {
                dc = dyn_cast<DeclContext>(d);
                if (!dc)
                    dc = d->getDeclContext();
            }
        }
        auto &id = m.Context->Idents.get(name);
        for (; dc; dc = dc->getParent()) {
            if (auto *md = dyn_cast<CXXMethodDecl>(dc))
                dc = md->getParent();
            for (auto *d : dc->lookup(DeclarationName(&id)))
                if (!isa<TagDecl>(d) && !isa<TypedefNameDecl>(d))
                    return true;
            if (auto *rd = dyn_cast<CXXRecordDecl>(dc);
                rd && rd->hasDefinition())
                for (auto &b : rd->bases())
                    if (auto *brd = b.getType()->getAsCXXRecordDecl())
                        for (auto *d : brd->lookup(DeclarationName(&id)))
                            if (!isa<TagDecl>(d) && !isa<TypedefNameDecl>(d))
                                return true;
        }
        return false;
    }

    static bool has_local(const Stmt *s, llvm::StringRef name)
    {
        if (!s)
            return false;
        if (auto *ds = dyn_cast<DeclStmt>(s))
            for (auto *d : ds->decls())
                if (auto *v = dyn_cast<VarDecl>(d);
                    v && v->getIdentifier() && v->getName() == name)
                    return true;
        for (const Stmt *c : s->children())
            if (has_local(c, name))
                return true;
        return false;
    }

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
        // namespace scope only (a local of an extern "C" or inline function is not
        // a name); extern "C" ones only from system headers: C names stay
        if (isa<ParmVarDecl>(d))
            return; // a parameter of a function type has file context
        if (!isa<EnumConstantDecl>(d)) {
            if (!d->getDeclContext()->getRedeclContext()->isFileContext())
                return;
            if (isa<LinkageSpecDecl>(d->getDeclContext()) &&
                !sm.isInSystemHeader(sm.getExpansionLoc(d->getLocation())))
                return;
        }
        // an enumerator of an enum inside a function or class is not the module's name
        if (auto *ec = dyn_cast<EnumConstantDecl>(d))
            if (!cast<Decl>(ec->getDeclContext())
                     ->getDeclContext()
                     ->getRedeclContext()
                     ->isFileContext())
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
        // a prototype, a forward declaration or an extern: not a definition
        bool declaration_only = false;
        if (auto *f = dyn_cast<FunctionDecl>(d))
            declaration_only = !f->doesThisDeclarationHaveABody();
        else if (auto *t = dyn_cast<TagDecl>(d))
            declaration_only = !t->isThisDeclarationADefinition();
        else if (auto *v = dyn_cast<VarDecl>(d))
            declaration_only = !v->isThisDeclarationADefinition();
        std::string line =
            std::string(kind) + " " + d->getName().str() + " " +
            std::string(llvm::sys::path::convert_to_slash(file)) +
            (macro ? " macro" : "") + (declaration_only ? " decl" : "");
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
    std::map<std::string, std::string>
        pastes; // PREFIX ## x: the namespace it gains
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
            if (a == "PASTE") {
                auto [prefix, ns] = b.trim().split(' ');
                pastes[prefix.str()] = ns.trim().str();
                continue;
            }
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
        // a constructor or destructor is written with its class's name
        if (auto *d = m.Nodes.getNodeAs<NamedDecl>("decl");
            d && (isa<CXXConstructorDecl>(d) || isa<CXXDestructorDecl>(d))) {
            auto *method = cast<CXXMethodDecl>(d);
            const CXXRecordDecl *record = method->getParent();
            if (method->isImplicit() || !record->getIdentifier())
                return;
            if (auto *n = map.find(record->getName())) {
                SourceLocation at = method->getLocation();
                if (isa<CXXDestructorDecl>(d) && !at.isMacroID())
                    at = Lexer::getLocForEndOfToken(
                        at, 0, sm, m.Context->getLangOpts()); // after '~'
                name_at(sm, at, last_component(*n), record->getName());
            }
            return;
        }
        if (auto *d = m.Nodes.getNodeAs<NamedDecl>("decl")) {
            const std::string *n = nullptr;
            if (d->getIdentifier())
                n = map.find(d->getName());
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
                // another module's entity of the same name: not this one
                if (!declared_in_module(sm, d))
                    return;
                // a prototype of the module's function in another module's file:
                // into a namespace block of its own, with its new name
                auto *fd = dyn_cast<FunctionDecl>(d);
                if (fd && !fd->doesThisDeclarationHaveABody() &&
                    i != std::string::npos && !fd->getEndLoc().isMacroID()) {
                    auto &lo = m.Context->getLangOpts();
                    SourceLocation end = Lexer::findLocationAfterToken(
                        fd->getEndLoc(), tok::semi, sm, lo, false);
                    if (end.isValid()) {
                        // from the start of a leading macro (VPRIV), which goes in the block too
                        SourceLocation begin =
                            sm.getExpansionLoc(fd->getBeginLoc());
                        {
                            // `VPRIV void f(...)` where VPRIV expands to nothing: the
                            // macro name before it on the line goes in the block too
                            unsigned col = sm.getSpellingColumnNumber(begin);
                            SourceLocation line = begin.getLocWithOffset(
                                -static_cast<int>(col - 1));
                            llvm::StringRef before(sm.getCharacterData(line),
                                                   col - 1);
                            if (llvm::Regex("^[[:space:]]*[A-Z_][A-Z0-9_]*[[:"
                                            "space:]]+$")
                                    .match(before))
                                begin = line;
                        }
                        // the block around it and the new name as separate edits, so the
                        // renames of the types inside the declaration apply too
                        edits.add(sm,
                                  CharSourceRange::getCharRange(begin, begin),
                                  "namespace " + n->substr(0, i) + " {\n");
                        edits.add(sm, CharSourceRange::getCharRange(end, end),
                                  "\n}");
                        name_at(sm, at, n->substr(i + 2), d->getName());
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
            const std::string *n = nullptr;
            if (d->getIdentifier())
                n = map.find(d->getName());
            if (n && !r->hasQualifier() && declared_in_module(sm, d))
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
            if (auto *n = map.find(d->getName());
                n && declared_in_module(sm, d)) {
                name_at(sm, at, *n, d->getName());
                forward_declare(m, *tl, d, *n);
            }
        }
    }

    // the entity is the module's: a declaration of it in the module's files
    // (another module's STV_DEFAULT of the same name is not)
    bool declared_in_module(const SourceManager &sm, const Decl *d)
    {
        // a name with the module's own prefix is the module's, even where only
        // another module's header declares it
        if (auto *nd = dyn_cast<NamedDecl>(d); nd && nd->getIdentifier())
            if (auto *n = map.find(nd->getName())) {
                auto q = n->find("::");
                if (q != std::string::npos &&
                    nd->getName().starts_with(n->substr(0, q) + "_"))
                    return true;
            }
        for (const Decl *r : d->redecls()) {
            SourceLocation at = sm.getExpansionLoc(r->getLocation());
            if (in_module_files(sm.getFilename(at)))
                return true;
        }
        return false;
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
        // the whole identifier: not cc_switch_case inside cc_switch_case_order
        if (llvm::StringRef(p, old.size()) != old ||
            Lexer::isAsciiIdentifierContinueChar(p[old.size()], LangOptions()))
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
        // `#define lex_find find_scalar` stands in for the function in another
        // configuration: the macro takes the new name, never the qualified one
        // (a use is written lex::find, and the macro replaces the `find`)
        if (auto *n = map.find(name.getIdentifierInfo()->getName()))
            put(name, last_component(*n));
        const Token *prev = nullptr;
        auto tokens = mi->tokens();
        for (size_t k = 0; k < tokens.size(); k++) {
            const Token &t = tokens[k];
            // standing alone between separators: (next) or , next ,
            bool alone =
                k + 1 < tokens.size() && (tokens[k + 1].is(tok::comma) ||
                                          tokens[k + 1].is(tok::r_paren));
            if (t.is(tok::hashhash) && prev && prev->getIdentifierInfo())
                pasted_prefix(*prev, mi);
            // a macro's own parameter is not the declaration of that name
            bool parameter = false;
            for (auto *p : mi->params())
                if (p == t.getIdentifierInfo())
                    parameter = true;
            // x.next and x->next name a member, not the declaration of that name
            if (prev && (prev->is(tok::period) || prev->is(tok::arrow)))
                parameter = true;
            // a plain word (next, size) in a macro body is more often a member
            // passed along than a function: left, the build says if wrong
            if (auto *ii0 = t.getIdentifierInfo();
                ii0 && alone && prev &&
                (prev->is(tok::comma) || prev->is(tok::l_paren)) &&
                ii0->getName().find('_') == llvm::StringRef::npos &&
                ii0->getName().lower() == ii0->getName().str())
                parameter = true;
            if (auto *ii = t.getIdentifierInfo(); ii && !parameter)
                if (auto *n = map.find(ii->getName()))
                    put(t, *n);
            prev = &t;
        }
    }

  private:
    // PREFIX ## x builds a name: when every name of the map that starts with
    // PREFIX only gains one namespace (an enumerator: VIR_OP_ ## x), that
    // namespace goes before PREFIX; otherwise the macro is listed
    void pasted_prefix(const Token &prefix, const MacroInfo *mi)
    {
        llvm::StringRef p = prefix.getIdentifierInfo()->getName();
        // a parameter is not a name of the module
        for (auto *param : mi->params())
            if (param->getName() == p)
                return;
        auto it = map.pastes.find(p.str());
        if (it == map.pastes.end()) {
            for (auto &[old, now] : map.names)
                if (llvm::StringRef(old).starts_with(p)) {
                    note(sm, prefix.getLocation(),
                         ("## builds a renamed name from " + p).str());
                    break;
                }
            return;
        }
        SourceLocation loc = prefix.getLocation();
        // inside the module's files the namespace is the enclosing one (and
        // KW_##k there may define the enumerators)
        if (!loc.isMacroID() && !in_module_files(sm.getFilename(loc)))
            edits.add(sm, CharSourceRange::getCharRange(loc, loc), it->second);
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

// index-to-range ---------------------------------------------------------
//
// for (T i = 0; i < N; i++) BODY, where every use of i in BODY is A[i] for
// one array A, becomes for (auto &x : vspan(A, N)) with each A[i] as x.  A
// range-based for reads A and N once, the index loop at every iteration, so
// the loop is rewritten only when BODY cannot change them:
//   - A and N are paths (a local or a parameter, then members through . and
//     ->) or N is an integer literal, written outside any macro;
//   - no part of a path (p, p->q, p->q.v) is assigned, incremented, has its
//     address taken, is bound to a non-const reference or is the object of a
//     non-const member call in BODY, and none whose value is a pointer to a
//     non-const object is used other than to reach a member or an element
//     (so it is never passed on, stored or returned);
//   - i is not changed in BODY.
// What a call reaches through another pointer is not seen: a body that
// grows the array through an alias keeps an index loop by hand.  The
// element is `auto` when it is a scalar only read, else `auto &`; its name
// is the array's name made singular, else the last word of the element
// type's name, else `entry`, never one the function or the file already
// uses.  `#include "common/span.h"` goes after the file's last include
// before the loop.

namespace index_to_range
{

const Expr *strip(const Expr *e)
{
    return e->IgnoreParenImpCasts();
}

// the local or parameter a path starts at, or null when e is not a path
const VarDecl *root_of(const Expr *e)
{
    e = strip(e);
    if (auto *d = dyn_cast<DeclRefExpr>(e)) {
        auto *v = dyn_cast<VarDecl>(d->getDecl());
        if (v && v->hasLocalStorage() && !isa<DecompositionDecl>(v))
            return v;
        return nullptr;
    }
    if (auto *m = dyn_cast<MemberExpr>(e)) {
        if (!isa<FieldDecl>(m->getMemberDecl()))
            return nullptr;
        return root_of(m->getBase());
    }
    return nullptr;
}

// the parts of a path, longest first: p->q.v, p->q, p
void parts_of(const Expr *e, std::vector<const Expr *> &out)
{
    e = strip(e);
    out.push_back(e);
    if (auto *m = dyn_cast<MemberExpr>(e))
        parts_of(m->getBase(), out);
}

llvm::FoldingSetNodeID id_of(const ASTContext &ctx, const Expr *e)
{
    llvm::FoldingSetNodeID id;
    strip(e)->Profile(id, ctx, true);
    return id;
}

bool non_const_pointer(QualType t)
{
    const auto *p = t->getAs<PointerType>();
    return p && !p->getPointeeType().isConstQualified();
}

bool is_keyword(ASTContext &ctx, llvm::StringRef name)
{
    return ctx.Idents.get(name).isKeyword(ctx.getLangOpts());
}

std::string singular(llvm::StringRef name)
{
    if (name.size() < 4)
        return "";
    if (name.ends_with("ies"))
        return (name.drop_back(3) + "y").str();
    if (name.ends_with("sses") || name.ends_with("xes") ||
        name.ends_with("shes") || name.ends_with("ches"))
        return name.drop_back(2).str();
    if (name.ends_with("ss") || name.ends_with("us") || name.ends_with("is"))
        return "";
    if (name.ends_with("s"))
        return name.drop_back(1).str();
    return "";
}

// the names a function's body declares or refers to
class Names : public RecursiveASTVisitor<Names>
{
  public:
    std::set<std::string> names;

    bool VisitNamedDecl(NamedDecl *d)
    {
        if (d->getIdentifier())
            names.insert(d->getName().str());
        return true;
    }

    bool VisitDeclRefExpr(DeclRefExpr *e)
    {
        if (e->getDecl()->getIdentifier())
            names.insert(e->getDecl()->getName().str());
        return true;
    }

    bool VisitTypeLoc(TypeLoc tl)
    {
        if (auto *t = tl.getType()->getAs<TypedefType>())
            names.insert(t->getDecl()->getName().str());
        if (auto *t = tl.getType()->getAsTagDecl())
            if (t->getIdentifier())
                names.insert(t->getName().str());
        return true;
    }
};

bool has_method(ASTContext &ctx, const CXXRecordDecl *record,
                llvm::StringRef name);

// the range: the object when A and N are its v and n and its type has
// begin() and end(), else its accessor whose body is
// `return vspan(A's field, N's field);` and whose elements are A's (a
// const and a non-const overload over an array field: the one the
// object's constness calls), else vspan(A, N)
std::string range_for(ASTContext &ctx, SourceManager &sm, const Expr *a,
                      const Expr *n, std::string &preferred)
{
    auto &lo = ctx.getLangOpts();
    std::string plain = "vspan(" + text_of(sm, lo, a->getSourceRange()) + ", " +
                        text_of(sm, lo, n->getSourceRange()) + ")";
    auto *ma = dyn_cast<MemberExpr>(a);
    auto *mn = dyn_cast<MemberExpr>(n);
    if (!ma || !mn || id_of(ctx, ma->getBase()) != id_of(ctx, mn->getBase()) ||
        ma->isArrow() != mn->isArrow())
        return plain;
    auto *record =
        dyn_cast<CXXRecordDecl>(ma->getMemberDecl()->getDeclContext());
    if (!record || ma->getBase()->getBeginLoc().isMacroID())
        return plain;
    std::string base = text_of(sm, lo, ma->getBase()->getSourceRange());
    auto *fa = ma->getMemberDecl();
    auto *fn = mn->getMemberDecl();
    if (fa->getName() == "v" && fn->getName() == "n" &&
        has_method(ctx, record, "begin") && has_method(ctx, record, "end")) {
        if (auto *leaf = dyn_cast<MemberExpr>(strip(ma->getBase())))
            preferred = singular(leaf->getMemberDecl()->getName());
        else if (auto *leaf = dyn_cast<DeclRefExpr>(strip(ma->getBase())))
            preferred = singular(leaf->getDecl()->getName());
        if (ma->isArrow())
            return "*" + base;
        return base;
    }
    for (auto *method : record->methods()) {
        if (method->getNumParams() != 0 || !method->getIdentifier() ||
            !method->hasBody())
            continue;
        auto *body = dyn_cast<CompoundStmt>(method->getBody());
        if (!body || body->size() != 1)
            continue;
        auto *ret = dyn_cast<ReturnStmt>(body->body_front());
        if (!ret || !ret->getRetValue())
            continue;
        auto *call = dyn_cast<CallExpr>(ret->getRetValue()->IgnoreImplicit());
        if (!call || call->getNumArgs() != 2 || !call->getDirectCallee() ||
            call->getDirectCallee()->getName() != "vspan")
            continue;
        auto *ca = dyn_cast<MemberExpr>(strip(call->getArg(0)));
        auto *cn = dyn_cast<MemberExpr>(strip(call->getArg(1)));
        if (!ca || !cn || ca->getMemberDecl() != fa ||
            cn->getMemberDecl() != fn ||
            !isa<CXXThisExpr>(strip(ca->getBase())) ||
            !isa<CXXThisExpr>(strip(cn->getBase())))
            continue;
        // the accessor's elements are A's, const included (a const
        // accessor over an array field gives const elements)
        auto *spec = dyn_cast_or_null<ClassTemplateSpecializationDecl>(
            method->getReturnType()->getAsCXXRecordDecl());
        if (!spec || spec->getTemplateArgs().size() < 1)
            continue;
        QualType element = a->getType()->getPointeeType();
        if (element.isNull())
            if (auto *array = ctx.getAsArrayType(a->getType()))
                element = array->getElementType();
        if (element.isNull() ||
            spec->getTemplateArgs()[0].getAsType().getCanonicalType() !=
                element.getCanonicalType())
            continue;
        std::string arrow = ".";
        if (ma->isArrow())
            arrow = "->";
        llvm::StringRef accessor = method->getName();
        accessor.consume_back("_range");
        preferred = singular(accessor);
        return base + arrow + method->getName().str() + "()";
    }
    return plain;
}

bool has_method(ASTContext &ctx, const CXXRecordDecl *record,
                llvm::StringRef name)
{
    for (auto *d : record->lookup(&ctx.Idents.get(name)))
        if (auto *m = dyn_cast<CXXMethodDecl>(d))
            if (m->getNumParams() == 0)
                return true;
    return false;
}

class IndexToRange : public MatchFinder::MatchCallback
{
  public:
    explicit IndexToRange(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        ctx = m.Context;
        sm = m.SourceManager;
        auto *loop = m.Nodes.getNodeAs<ForStmt>("loop");
        auto *index = m.Nodes.getNodeAs<VarDecl>("i");
        auto *count = m.Nodes.getNodeAs<Expr>("n");
        if (!loop || !index || !count)
            return;
        if (!edits.may_edit(*sm, loop->getBeginLoc()) ||
            loop->getRParenLoc().isMacroID() ||
            loop->getBody()->getEndLoc().isMacroID())
            return;
        // one file: the loop's header and its body are where the edits go
        if (sm->getFileID(loop->getBeginLoc()) !=
            sm->getFileID(loop->getBody()->getEndLoc()))
            return;
        const Expr *n = strip(count);
        if (!isa<IntegerLiteral>(n) && !root_of(n))
            return;
        if (n->getBeginLoc().isMacroID())
            return;

        // every use of i: the index of A[i], one A
        uses.clear();
        array = nullptr;
        bad = false;
        this->index = index;
        visit(loop->getBody());
        if (bad || uses.empty() || !array || !root_of(array))
            return;
        if (array->getBeginLoc().isMacroID())
            return;
        QualType element = uses[0]->getType();
        if (element.isNull() || element->isIncompleteType() ||
            element->isFunctionType())
            return;

        // nothing in the body changes A or N, or lets them escape
        parts.clear();
        parts_of(array, parts);
        if (!isa<IntegerLiteral>(n))
            parts_of(n, parts);
        part_ids.clear();
        for (auto *p : parts)
            part_ids.push_back(id_of(*ctx, p));
        if (!body_keeps_parts(loop->getBody()))
            return;

        const FunctionDecl *function = enclosing_function(loop);
        if (!function)
            return;
        current = loop->getSourceRange();
        preferred.clear();
        std::string range = range_text(array, n);
        std::string name = choose_name(function, array, element);
        if (name.empty()) {
            note(*sm, loop->getBeginLoc(), "no free name for the element");
            return;
        }

        // a scalar only read is a copy, a record only read a const reference
        bool mutated = false;
        bool read_only = true;
        {
            ExprMutationAnalyzer analyzer(*loop->getBody(), *ctx);
            for (auto *u : uses) {
                if (analyzer.isMutated(u))
                    mutated = true;
                if (!value_read(u))
                    read_only = false;
            }
        }
        std::string binding = "auto &";
        if (element->isScalarType() && !mutated && read_only)
            binding = "auto ";
        else if (!element->isScalarType() && !mutated &&
                 !element.isConstQualified())
            binding = "const auto &";

        if (!add_include(loop->getBeginLoc()))
            return;
        auto &lo = ctx->getLangOpts();
        std::string header = "(" + binding + name + " : " + range + ")";
        edits.add(*sm,
                  CharSourceRange::getTokenRange(loop->getLParenLoc(),
                                                 loop->getRParenLoc()),
                  header);
        for (auto *u : uses)
            edits.add(*sm, CharSourceRange::getTokenRange(u->getSourceRange()),
                      name);
        taken[function].push_back({name, loop->getSourceRange()});
        report_pair(loop, array, n);
    }

    std::string range_text(const Expr *a, const Expr *n)
    {
        return range_for(*ctx, *sm, a, n, preferred);
    }

    // which record's two fields the loop ran over: what an accessor or a
    // container type would serve (the notes of --dry-run)
    void report_pair(const ForStmt *loop, const Expr *a, const Expr *n)
    {
        auto *ma = dyn_cast<MemberExpr>(a);
        auto *mn = dyn_cast<MemberExpr>(n);
        if (!ma || !mn ||
            id_of(*ctx, ma->getBase()) != id_of(*ctx, mn->getBase()))
            return;
        auto *r = dyn_cast<RecordDecl>(ma->getMemberDecl()->getDeclContext());
        if (!r)
            return;
        std::string rname = r->getName().str();
        if (rname.empty())
            if (auto *td = r->getTypedefNameForAnonDecl())
                rname = td->getName().str();
        if (rname.empty())
            rname = "(anonymous)";
        note(*sm, loop->getBeginLoc(),
             "pair " + rname + " " + ma->getMemberDecl()->getName().str() +
                 " " + mn->getMemberDecl()->getName().str());
    }

  private:
    Edits &edits;
    ASTContext *ctx = nullptr;
    SourceManager *sm = nullptr;
    const VarDecl *index = nullptr;
    const Expr *array = nullptr;
    std::vector<const ArraySubscriptExpr *> uses;
    std::vector<const Expr *> parts;
    std::vector<llvm::FoldingSetNodeID> part_ids;
    bool bad = false;
    // the names this rule gave, with their loop: a nested loop needs another
    std::map<const FunctionDecl *,
             std::vector<std::pair<std::string, SourceRange>>>
        taken;
    SourceRange current;
    // the element's name the range suggests (a container's, an accessor's)
    std::string preferred;
    std::map<const FunctionDecl *, std::set<std::string>> function_names;

    const Stmt *parent_of(const Stmt *s)
    {
        auto parents = ctx->getParents(*s);
        if (parents.size() != 1)
            return nullptr;
        return parents[0].get<Stmt>();
    }

    // the first parent that is not a parenthesis or an implicit cast
    const Stmt *user_of(const Expr *e, const Expr **child, bool *read)
    {
        const Stmt *s = e;
        *read = false;
        for (;;) {
            const Stmt *p = parent_of(s);
            if (!p)
                return nullptr;
            if (auto *c = dyn_cast<ImplicitCastExpr>(p)) {
                if (c->getCastKind() == CK_LValueToRValue)
                    *read = true;
                s = p;
                continue;
            }
            if (isa<ParenExpr>(p)) {
                s = p;
                continue;
            }
            *child = cast<Expr>(s);
            return p;
        }
    }

    bool value_read(const ArraySubscriptExpr *u)
    {
        const Expr *child = nullptr;
        bool read = false;
        user_of(u, &child, &read);
        return read;
    }

    // the uses of i, all A[i] with one A
    void visit(const Stmt *s)
    {
        if (!s || bad)
            return;
        if (auto *d = dyn_cast<DeclRefExpr>(s))
            if (d->getDecl() == index) {
                use_of_index(d);
                return;
            }
        for (auto *c : s->children())
            visit(c);
    }

    void use_of_index(const DeclRefExpr *d)
    {
        const Stmt *s = d;
        const Stmt *p = parent_of(s);
        while (p && (isa<ImplicitCastExpr>(p) || isa<ParenExpr>(p))) {
            s = p;
            p = parent_of(p);
        }
        auto *sub = p ? dyn_cast<ArraySubscriptExpr>(p) : nullptr;
        if (!sub || sub->getIdx() != s || sub->getBeginLoc().isMacroID() ||
            sub->getEndLoc().isMacroID()) {
            bad = true;
            return;
        }
        const Expr *base = sub->getBase();
        if (!base->getType()->isPointerType()) {
            bad = true;
            return;
        }
        if (!array)
            array = strip(base);
        else if (id_of(*ctx, array) != id_of(*ctx, base)) {
            bad = true;
            return;
        }
        // i before A: the base is written after the index
        if (sm->isBeforeInTranslationUnit(sub->getIdx()->getBeginLoc(),
                                          base->getBeginLoc())) {
            bad = true;
            return;
        }
        uses.push_back(sub);
    }

    int part_index(const Expr *e)
    {
        auto id = id_of(*ctx, e);
        for (size_t k = 0; k < part_ids.size(); k++)
            if (part_ids[k] == id)
                return (int)k;
        return -1;
    }

    bool body_keeps_parts(const Stmt *body)
    {
        bool ok = true;
        std::function<void(const Stmt *)> walk = [&](const Stmt *s) {
            if (!s || !ok)
                return;
            if (auto *e = dyn_cast<Expr>(s))
                if ((isa<DeclRefExpr>(e) || isa<MemberExpr>(e)) &&
                    part_index(e) >= 0 && !use_keeps(e)) {
                    ok = false;
                    return;
                }
            for (auto *c : s->children())
                walk(c);
        };
        walk(body);
        return ok;
    }

    // is this use of a part of A's or N's path one that leaves it as it is
    bool use_keeps(const Expr *e)
    {
        const Expr *child = nullptr;
        bool read = false;
        const Stmt *user = user_of(e, &child, &read);
        if (!user)
            return false;
        if (auto *m = dyn_cast<MemberExpr>(user))
            return m->getBase() == child;
        if (auto *sub = dyn_cast<ArraySubscriptExpr>(user))
            return sub->getBase() == child;
        if (isa<UnaryExprOrTypeTraitExpr>(user))
            return true;
        if (auto *b = dyn_cast<BinaryOperator>(user))
            if (b->isComparisonOp() || b->isLogicalOp())
                return read;
        if (auto *u = dyn_cast<UnaryOperator>(user))
            if (u->getOpcode() == UO_LNot)
                return read;
        if (read) {
            // a value: a pointer to a non-const object must not go on
            return !non_const_pointer(e->getType());
        }
        if (auto *construct = dyn_cast<CXXConstructExpr>(user)) {
            auto *ctor = construct->getConstructor();
            if (construct->getNumArgs() == 1 && ctor->getNumParams() == 1) {
                QualType p = ctor->getParamDecl(0)->getType();
                return p->isReferenceType() &&
                       p->getPointeeType().isConstQualified();
            }
            return false;
        }
        return false;
    }

    const FunctionDecl *enclosing_function(const Stmt *s)
    {
        DynTypedNode node = DynTypedNode::create(*s);
        for (;;) {
            auto parents = ctx->getParents(node);
            if (parents.empty())
                return nullptr;
            node = parents[0];
            if (auto *f = node.get<FunctionDecl>())
                return f;
        }
    }

    bool overlaps(SourceRange a, SourceRange b)
    {
        return !sm->isBeforeInTranslationUnit(a.getEnd(), b.getBegin()) &&
               !sm->isBeforeInTranslationUnit(b.getEnd(), a.getBegin());
    }

    bool free_name(const FunctionDecl *function, const std::string &name)
    {
        if (name.size() < 3 || is_keyword(*ctx, name))
            return false;
        auto &id = ctx->Idents.get(name);
        if (id.hasMacroDefinition())
            return false;
        if (!ctx->getTranslationUnitDecl()->lookup(&id).empty())
            return false;
        auto it = function_names.find(function);
        if (it == function_names.end()) {
            Names names;
            names.TraverseDecl(const_cast<FunctionDecl *>(function));
            it = function_names.emplace(function, names.names).first;
        }
        if (it->second.count(name))
            return false;
        for (auto &[given, range] : taken[function])
            if (given == name && overlaps(range, current))
                return false;
        // a member of the class the function belongs to
        if (auto *method = dyn_cast<CXXMethodDecl>(function))
            if (!method->getParent()->lookup(&id).empty())
                return false;
        return true;
    }

    std::string choose_name(const FunctionDecl *function, const Expr *a,
                            QualType element)
    {
        std::vector<std::string> candidates;
        candidates.push_back(preferred);
        const NamedDecl *leaf = nullptr;
        if (auto *d = dyn_cast<DeclRefExpr>(a))
            leaf = d->getDecl();
        else if (auto *m = dyn_cast<MemberExpr>(a))
            leaf = m->getMemberDecl();
        if (leaf && leaf->getIdentifier())
            candidates.push_back(singular(leaf->getName()));
        std::string type_name;
        QualType t = element.getUnqualifiedType();
        if (auto *td = t->getAs<TypedefType>())
            type_name = td->getDecl()->getName().str();
        else if (auto *tag = t->getAsTagDecl())
            if (tag->getIdentifier())
                type_name = tag->getName().str();
        if (!type_name.empty()) {
            auto last = llvm::StringRef(type_name).rsplit('_').second;
            if (last.empty())
                last = type_name;
            if (last != "t")
                candidates.push_back(last.lower());
        }
        candidates.push_back("entry");
        candidates.push_back("item");
        for (auto &c : candidates)
            if (!c.empty() && free_name(function, c))
                return c;
        return "";
    }

    // #include "common/span.h" in the loop's file, after the last include of
    // its leading lines (comments and preprocessor lines only, outside any
    // #if but a header's include guard); false when there is none
    bool add_include(SourceLocation at)
    {
        FileID file = sm->getFileID(sm->getExpansionLoc(at));
        llvm::StringRef text = sm->getBufferData(file);
        if (text.contains("#include \"common/span.h\""))
            return true;
        size_t after = llvm::StringRef::npos;
        bool comment = false;
        bool continued = false;
        bool guard = false;
        int depth = 0;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == llvm::StringRef::npos)
                end = text.size();
            llvm::StringRef line = text.slice(pos, end).trim();
            bool was_continued = continued;
            continued = line.ends_with("\\");
            if (comment) {
                if (line.contains("*/"))
                    comment = false;
            } else if (was_continued || line.empty() ||
                       line.starts_with("//")) {
            } else if (line.starts_with("/*")) {
                comment = !line.contains("*/");
            } else if (line.starts_with("#")) {
                llvm::StringRef d = line.drop_front(1).ltrim();
                if (d.starts_with("if")) {
                    if (depth == 0 && after == llvm::StringRef::npos &&
                        d.starts_with("ifndef"))
                        guard = true;
                    depth++;
                } else if (d.starts_with("endif")) {
                    depth--;
                } else if (d.starts_with("include ") &&
                           depth == (guard ? 1 : 0)) {
                    after = end;
                }
            } else {
                break;
            }
            pos = end + 1;
        }
        if (after == llvm::StringRef::npos || after >= text.size())
            return false;
        SourceLocation where =
            sm->getLocForStartOfFile(file).getLocWithOffset((int)after + 1);
        edits.add(*sm, CharSourceRange::getCharRange(where, where),
                  "#include \"common/span.h\"\n");
        return true;
    }
};

} // namespace index_to_range

// span-parameter ---------------------------------------------------------
//
// A pointer and a count among a function's parameters, `T *p, I n`,
// become one `vspan_range<T> p` (common/span.h): in the body vspan(p, n)
// becomes p and n becomes p.size(); every call passes one range, the
// container or accessor index-to-range would use, else vspan(a, b).  Only
// when the function is defined in the main file with internal linkage and
// no other declaration, is not a template, every reference to it is the
// callee of a call outside any macro, and the file names it no more often
// than the compiled code does (no call in an #if branch left out); p is
// used only as p[i] or in vspan(p, n), n only read, and only in vspan(p, n)
// unless I is size_t.  T is not a character type: a string view's job.

namespace span_parameter
{

using index_to_range::strip;

class SpanParameter : public MatchFinder::MatchCallback
{
  public:
    explicit SpanParameter(Edits &e) : edits(e)
    {
    }

    void run(const MatchFinder::MatchResult &m) override
    {
        ctx = m.Context;
        sm = m.SourceManager;
        if (auto *f = m.Nodes.getNodeAs<FunctionDecl>("function"))
            functions.push_back(f);
        if (auto *r = m.Nodes.getNodeAs<DeclRefExpr>("ref"))
            if (auto *f = dyn_cast<FunctionDecl>(r->getDecl()))
                refs[f->getCanonicalDecl()].push_back(r);
    }

    void onEndOfTranslationUnit() override
    {
        for (auto *f : functions)
            convert(f);
        functions.clear();
        refs.clear();
        names_by_file.clear();
    }

  private:
    Edits &edits;
    ASTContext *ctx = nullptr;
    SourceManager *sm = nullptr;
    std::vector<const FunctionDecl *> functions;
    std::map<const FunctionDecl *, std::vector<const DeclRefExpr *>> refs;

    std::string reason;

    struct Use {
        const Expr *expr;
        std::string text;
    };

    const Stmt *parent_of(const Stmt *s)
    {
        auto parents = ctx->getParents(*s);
        if (parents.size() != 1)
            return nullptr;
        return parents[0].get<Stmt>();
    }

    const Stmt *user_of(const Stmt *s, const Stmt **child)
    {
        for (;;) {
            const Stmt *p = parent_of(s);
            if (!p)
                return nullptr;
            if (isa<ImplicitCastExpr>(p) || isa<ParenExpr>(p)) {
                s = p;
                continue;
            }
            *child = s;
            return p;
        }
    }

    // a count read whose type no longer matters: a comparison with an
    // unsigned value, or a truth value
    bool size_neutral(const Expr *read)
    {
        const Stmt *child = nullptr;
        const Stmt *user = user_of(read, &child);
        if (!user)
            return false;
        if (auto *b = dyn_cast<BinaryOperator>(user)) {
            if (b->isLogicalOp())
                return true;
            if (!b->isComparisonOp())
                return false;
            const Expr *other = b->getLHS();
            if (other->IgnoreParenImpCasts() == strip(cast<Expr>(child)))
                other = b->getRHS();
            QualType t = strip(other)->getType();
            return t->isUnsignedIntegerType();
        }
        if (auto *u = dyn_cast<UnaryOperator>(user))
            return u->getOpcode() == UO_LNot;
        if (isa<IfStmt>(user) || isa<WhileStmt>(user) ||
            isa<ConditionalOperator>(user))
            return true;
        if (auto *c = dyn_cast<ImplicitCastExpr>(user))
            return c->getCastKind() == CK_IntegralToBoolean;
        return false;
    }

    bool is_vspan_pair(const CallExpr *call, const ParmVarDecl *p,
                       const ParmVarDecl *n)
    {
        auto *callee = call->getDirectCallee();
        if (!callee || callee->getName() != "vspan" || call->getNumArgs() != 2)
            return false;
        auto *a = dyn_cast<DeclRefExpr>(strip(call->getArg(0)));
        auto *b = dyn_cast<DeclRefExpr>(strip(call->getArg(1)));
        return a && b && a->getDecl() == p && b->getDecl() == n;
    }

    // the edits in the body, or false when p or n is used another way
    bool body_uses(const Stmt *body, const ParmVarDecl *p, const ParmVarDecl *n,
                   bool size_t_count, std::vector<Use> &out)
    {
        bool ok = true;
        std::set<const CallExpr *> pairs;
        std::function<void(const Stmt *)> walk = [&](const Stmt *s) {
            if (!s || !ok)
                return;
            if (auto *d = dyn_cast<DeclRefExpr>(s)) {
                if (d->getDecl() == p || d->getDecl() == n) {
                    const Stmt *child = nullptr;
                    const Stmt *user = user_of(d, &child);
                    if (!user || d->getBeginLoc().isMacroID()) {
                        ok = false;
                        reason = "used in a macro";
                        return;
                    }
                    if (auto *call = dyn_cast<CallExpr>(user))
                        if (is_vspan_pair(call, p, n)) {
                            if (pairs.insert(call).second)
                                out.push_back({call, p->getName().str()});
                            return;
                        }
                    if (d->getDecl() == p) {
                        auto *sub = dyn_cast<ArraySubscriptExpr>(user);
                        if (!sub || sub->getBase() != child) {
                            ok = false;
                            reason = "the pointer is used other than p[i]";
                        }
                        return;
                    }
                    // n: a read, and size_t, to become p.size(); another
                    // integer only where size_t changes no type after it
                    auto *cast = dyn_cast<ImplicitCastExpr>(parent_of(d));
                    if (cast && cast->getCastKind() == CK_LValueToRValue &&
                        !size_t_count && size_neutral(cast)) {
                        out.push_back({d, p->getName().str() + ".size()"});
                        return;
                    }
                    if (!size_t_count || !cast ||
                        cast->getCastKind() != CK_LValueToRValue) {
                        ok = false;
                        if (!size_t_count)
                            reason = "the count is read and not a size_t";
                        else
                            reason = "the count is changed";
                        return;
                    }
                    out.push_back({d, p->getName().str() + ".size()"});
                    return;
                }
            }
            for (auto *c : s->children())
                walk(c);
        };
        walk(body);
        return ok;
    }

    // how many times the TU's files (those under an editable path) name the
    // function: each file lexed once
    std::map<FileID, llvm::StringMap<unsigned>> names_by_file;

    unsigned mentions(const FunctionDecl *f)
    {
        if (names_by_file.empty())
            for (auto it = sm->fileinfo_begin(); it != sm->fileinfo_end();
                 ++it) {
                FileID file = sm->translateFile(it->first);
                if (file.isInvalid())
                    continue;
                auto &counts = names_by_file[file];
                llvm::StringRef text = sm->getBufferData(file);
                Lexer lexer(sm->getLocForStartOfFile(file), ctx->getLangOpts(),
                            text.begin(), text.begin(), text.end());
                Token tok;
                for (;;) {
                    bool last = lexer.LexFromRawLexer(tok);
                    if (tok.is(tok::raw_identifier))
                        counts[tok.getRawIdentifier()]++;
                    if (last)
                        break;
                }
            }
        unsigned count = 0;
        for (auto &[file, counts] : names_by_file) {
            auto it = counts.find(f->getName());
            if (it != counts.end())
                count += it->second;
        }
        return count;
    }

    bool character(QualType t)
    {
        t = t.getCanonicalType().getUnqualifiedType();
        return t->isCharType() || t->isChar8Type();
    }

    // the first T *p, I n pair among f's parameters, or k = -1
    int pair_of(const FunctionDecl *f)
    {
        for (unsigned k = 0; k + 1 < f->getNumParams(); k++) {
            const ParmVarDecl *p = f->getParamDecl(k);
            const ParmVarDecl *n = f->getParamDecl(k + 1);
            QualType pt = p->getType();
            if (!pt->isPointerType() || !n->getType()->isIntegerType() ||
                n->getType()->isBooleanType() || !p->getIdentifier() ||
                !n->getIdentifier())
                continue;
            QualType element = pt->getPointeeType();
            if (element->isVoidType() || element->isFunctionType() ||
                element->isIncompleteType() || character(element))
                continue;
            return (int)k;
        }
        return -1;
    }

    void convert(const FunctionDecl *f)
    {
        if (!f->hasBody() || !f->isThisDeclarationADefinition() ||
            !edits.may_edit(*sm, f->getLocation()) || pair_of(f) < 0)
            return;
        // in a .cpp file: a header's static function is also another TU's
        if (!sm->getFilename(f->getLocation()).ends_with(".cpp"))
            return;
        const char *why = nullptr;
        if (f->isExternallyVisible())
            why = "external linkage";
        else if (f->isTemplated() || f->isVariadic() || f->isMain() ||
                 isa<CXXMethodDecl>(f))
            why = "a template, variadic, main or a method";
        else
            for (auto *d : f->redecls())
                if (d != f && (!edits.may_edit(*sm, d->getLocation()) ||
                               d->getNumParams() != f->getNumParams()))
                    why = "a declaration that cannot be edited";
        if (why) {
            note(*sm, f->getLocation(), std::string("pair kept: ") + why);
            return;
        }
        for (unsigned k = 0; k + 1 < f->getNumParams(); k++) {
            const ParmVarDecl *p = f->getParamDecl(k);
            const ParmVarDecl *n = f->getParamDecl(k + 1);
            QualType pt = p->getType();
            if (!pt->isPointerType() || !n->getType()->isIntegerType() ||
                n->getType()->isBooleanType() || !p->getIdentifier() ||
                !n->getIdentifier())
                continue;
            QualType element = pt->getPointeeType();
            if (element->isVoidType() || element->isFunctionType() ||
                element->isIncompleteType() || character(element))
                continue;
            if (try_pair(f, p, n))
                return; // one pair per run: the calls' edits stay apart
        }
    }

    bool try_pair(const FunctionDecl *f, const ParmVarDecl *p,
                  const ParmVarDecl *n)
    {
        auto &lo = ctx->getLangOpts();
        bool size_t_count = ctx->hasSameType(n->getType().getUnqualifiedType(),
                                             ctx->getSizeType());
        std::vector<Use> uses;
        if (!body_uses(f->getBody(), p, n, size_t_count, uses)) {
            note(*sm, p->getLocation(), "pair kept: " + reason);
            return false;
        }
        // the calls
        auto &calls = refs[f->getCanonicalDecl()];
        if (calls.empty())
            return false;
        unsigned k = p->getFunctionScopeIndex();
        std::vector<std::pair<const CallExpr *, std::string>> args;
        for (auto *r : calls) {
            const Stmt *child = nullptr;
            const Stmt *user = user_of(r, &child);
            auto *call = user ? dyn_cast<CallExpr>(user) : nullptr;
            if (!call || call->getCallee()->IgnoreParenImpCasts() != r ||
                call->getBeginLoc().isMacroID() ||
                call->getEndLoc().isMacroID() || call->getNumArgs() <= k + 1) {
                note(*sm, r->getLocation(),
                     "pair kept: a use that is not a plain call");
                return false;
            }
            const Expr *a = call->getArg(k);
            const Expr *b = call->getArg(k + 1);
            if (a->getBeginLoc().isMacroID() || b->getEndLoc().isMacroID() ||
                !edits.may_edit(*sm, a->getBeginLoc()))
                return false;
            std::string text;
            if (a->isNullPointerConstant(*ctx,
                                         Expr::NPC_ValueDependentIsNotNull))
                text = "{}";
            else
                text = range_text(strip(a), strip(b));
            args.push_back({call, text});
        }
        // every mention in the file is the definition or a call seen here
        unsigned declarations = 0;
        for (auto *d : f->redecls()) {
            (void)d;
            declarations++;
        }
        if (mentions(f) != calls.size() + declarations) {
            note(*sm, f->getLocation(),
                 "pair kept: named where the compiled code does not call it");
            return false;
        }

        // the parameter
        auto ptl = p->getTypeSourceInfo()->getTypeLoc().getAs<PointerTypeLoc>();
        if (ptl.isNull() || p->getBeginLoc().isMacroID() ||
            n->getEndLoc().isMacroID())
            return false;
        // the element as written, qualifiers included: the text before '*'
        std::string element =
            Lexer::getSourceText(CharSourceRange::getCharRange(
                                     p->getBeginLoc(), ptl.getStarLoc()),
                                 *sm, lo)
                .rtrim()
                .str();
        if (element.empty())
            return false;
        if (!edits.may_edit(*sm, p->getBeginLoc()))
            return false;
        for (auto *d : f->redecls()) {
            const ParmVarDecl *dp = d->getParamDecl(p->getFunctionScopeIndex());
            const ParmVarDecl *dn = d->getParamDecl(n->getFunctionScopeIndex());
            if (dp->getBeginLoc().isMacroID() || dn->getEndLoc().isMacroID())
                return false;
        }
        std::string parameter =
            "vspan_range<" + element + "> " + p->getName().str();
        edits.add(
            *sm,
            CharSourceRange::getTokenRange(p->getBeginLoc(), n->getEndLoc()),
            parameter);
        for (auto *d : f->redecls()) {
            if (d == f)
                continue;
            const ParmVarDecl *dp = d->getParamDecl(p->getFunctionScopeIndex());
            const ParmVarDecl *dn = d->getParamDecl(n->getFunctionScopeIndex());
            std::string text = "vspan_range<" + element + ">";
            if (dp->getIdentifier())
                text += " " + dp->getName().str();
            edits.add(*sm,
                      CharSourceRange::getTokenRange(dp->getBeginLoc(),
                                                     dn->getEndLoc()),
                      text);
            add_include(d->getLocation());
        }
        for (auto &u : uses)
            edits.add(*sm,
                      CharSourceRange::getTokenRange(u.expr->getSourceRange()),
                      u.text);
        for (auto &[call, text] : args) {
            const Expr *a = call->getArg(k);
            const Expr *b = call->getArg(k + 1);
            edits.add(*sm,
                      CharSourceRange::getTokenRange(a->getBeginLoc(),
                                                     b->getEndLoc()),
                      text);
        }
        add_include(f->getLocation());
        return true;
    }

    // a fixed array whose length b is, else index-to-range's choice
    std::string range_text(const Expr *a, const Expr *b)
    {
        if (auto *d = dyn_cast<DeclRefExpr>(a))
            if (auto *array = ctx->getAsConstantArrayType(d->getType())) {
                Expr::EvalResult r;
                if (!b->isValueDependent() && b->EvaluateAsInt(r, *ctx) &&
                    r.Val.getInt().getZExtValue() == array->getZExtSize())
                    return text_of(*sm, ctx->getLangOpts(),
                                   d->getSourceRange());
            }
        std::string unused;
        return index_to_range::range_for(*ctx, *sm, a, b, unused);
    }

    void add_include(SourceLocation at)
    {
        FileID file = sm->getFileID(at);
        llvm::StringRef text = sm->getBufferData(file);
        if (text.contains("#include \"common/span.h\""))
            return;
        size_t after = llvm::StringRef::npos;
        size_t pos = 0;
        while (pos < text.size()) {
            size_t end = text.find('\n', pos);
            if (end == llvm::StringRef::npos)
                break;
            llvm::StringRef line = text.slice(pos, end).trim();
            if (line.starts_with("#include "))
                after = end;
            else if (!line.empty() && !line.starts_with("#") &&
                     !line.starts_with("/") && !line.starts_with("*"))
                break;
            pos = end + 1;
        }
        if (after == llvm::StringRef::npos)
            return;
        SourceLocation where =
            sm->getLocForStartOfFile(file).getLocWithOffset((int)after + 1);
        edits.add(*sm, CharSourceRange::getCharRange(where, where),
                  "#include \"common/span.h\"\n");
    }
};

} // namespace span_parameter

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
        if (!sources.empty())
            tu.MainSourceFile = sources[0];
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
        static Conditional c(edits);
        finder.addMatcher(conditionalOperator().bind("op"), &c);
    } else if (rule_name == "named-casts") {
        static NamedCasts nc(edits);
        finder.addMatcher(cStyleCastExpr().bind("cast"), &nc);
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
        finder.addMatcher(
            namedDecl(anyOf(hasDeclContext(translationUnitDecl()),
                            hasDeclContext(namespaceDecl()),
                            hasDeclContext(
                                linkageSpecDecl()), // libc's, in extern "C"
                            enumConstantDecl()))
                .bind("decl"),
            &list);
    } else if (rule_name == "index-to-range") {
        static index_to_range::IndexToRange rule(edits);
        auto is_index = declRefExpr(to(varDecl(equalsBoundNode("i"))));
        finder.addMatcher(
            forStmt(hasLoopInit(declStmt(hasSingleDecl(
                        varDecl(hasType(isInteger()),
                                hasInitializer(ignoringParenImpCasts(
                                    integerLiteral(equals(0)))))
                            .bind("i")))),
                    hasCondition(
                        binaryOperator(hasOperatorName("<"),
                                       hasLHS(ignoringParenImpCasts(is_index)),
                                       hasRHS(expr().bind("n")))),
                    hasIncrement(unaryOperator(hasOperatorName("++"),
                                               hasUnaryOperand(is_index))))
                .bind("loop"),
            &rule);
    } else if (rule_name == "span-parameter") {
        static span_parameter::SpanParameter rule(edits);
        finder.addMatcher(functionDecl(isDefinition()).bind("function"), &rule);
        finder.addMatcher(declRefExpr(to(functionDecl())).bind("ref"), &rule);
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
