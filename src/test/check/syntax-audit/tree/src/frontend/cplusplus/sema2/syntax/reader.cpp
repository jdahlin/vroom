// the readers themselves are in sema2/syntax/: no finding
namespace cplusplus
{
struct SyntaxRef {
    SyntaxRef operator[](int position) const;
    SyntaxRef condition() const;
};

SyntaxRef named(SyntaxRef statement)
{
    return statement.condition();
}

SyntaxRef reader(SyntaxRef statement)
{
    return statement[2];
}
} // namespace cplusplus
