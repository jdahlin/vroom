// rules read the syntax through its named readers, never a child by its position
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

SyntaxRef by_position(SyntaxRef statement)
{
    return statement[2];
}
} // namespace cplusplus
