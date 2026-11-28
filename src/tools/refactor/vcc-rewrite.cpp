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
#include "clang/AST/Decl.h"
#include "clang/AST/TypeLoc.h"
#include "clang/ASTMatchers/ASTMatchFinder.h"
#include "clang/ASTMatchers/ASTMatchers.h"
#include "clang/Basic/SourceManager.h"
#include "clang/Lex/Lexer.h"
#include "clang/Tooling/CommonOptionsParser.h"
#include "clang/Tooling/Core/Replacement.h"
#include "clang/Tooling/ReplacementsYaml.h"
#include "clang/Tooling/Tooling.h"
#include "llvm/Support/CommandLine.h"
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

} // namespace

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
    } else {
        llvm::errs() << "vcc-rewrite: unknown rule '" << rule_name
                     << "' (conditional-to-if, struct-spelling)\n";
        return 2;
    }
    int status = tool.run(tooling::newFrontendActionFactory(&finder).get());
    if (!export_fixes.empty()) {
        tooling::TranslationUnitReplacements tu;
        tu.MainSourceFile = parser->getSourcePathList().empty()
                                ? ""
                                : parser->getSourcePathList()[0];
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
