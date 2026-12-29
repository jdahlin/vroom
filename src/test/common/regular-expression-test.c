/* Unit test of common/regular-expression.h: patterns with what they find, and what is no pattern. */
#include "check.h"
#include "common/regular-expression.h"

static bool finds(const char *pattern, const char *text)
{
	common::RegularExpression expression(pattern, strlen(pattern));
	CHECK(!expression.error());
	return expression.search(text, strlen(text));
}

static bool wrong(const char *pattern)
{
	common::RegularExpression expression(pattern, strlen(pattern));
	return expression.error() != NULL;
}

int main(void)
{
	CHECK(finds("", ""));
	CHECK(finds("b", "abc"));
	CHECK(!finds("d", "abc"));
	CHECK(finds("a.c", "xa\nc"));
	CHECK(finds("^abc$", "abc"));
	CHECK(!finds("^bc", "abc"));
	CHECK(!finds("ab$", "abc"));
	CHECK(finds("(std::)?(array|vector)<.*>", "of 'vector<int>'"));
	CHECK(!finds("^(std::)?(array|vector)<", "xvector<"));
	CHECK(finds("^(a|b|cd)*$", "abcdcda"));
	CHECK(!finds("^(a|b|cd)*$", "abcda" "c"));
	CHECK(finds("^(a*)*$", "aaaa"));
	CHECK(!finds("^(a*)*$", "aaaab"));
	CHECK(finds("^a+b?$", "aa"));
	CHECK(!finds("^a+b?$", "b"));
	CHECK(finds("^a{2,3}$", "aaa"));
	CHECK(!finds("^a{2,3}$", "aaaa"));
	CHECK(!finds("^a{2}$", "a"));
	CHECK(finds("^(ab){2,}$", "ababab"));
	CHECK(finds("^[a-c_]+[^0-9]$", "ab_x"));
	CHECK(!finds("^[a-c_]+[^0-9]$", "ab_7"));
	CHECK(finds("[]x]", "]"));
	CHECK(finds("^[[:digit:][:space:]]+$", "1 2"));
	CHECK(finds("\\(\\)\\{", "f(){"));
	CHECK(finds("(|x)y", "y"));
	CHECK(finds("a{", "a{"));
	CHECK(wrong("("));
	CHECK(wrong(")"));
	CHECK(wrong("*a"));
	CHECK(wrong("[a"));
	CHECK(wrong("[z-a]"));
	CHECK(wrong("[[:nope:]]"));
	CHECK(wrong("a\\"));
	CHECK(wrong("a{3,2}"));
	CHECK(wrong("((((a{255}){255}){255}){255})"));
	/* (backtracking would take 2^40 steps) */
	char many[100] = "^";
	for (int i = 0; i < 40; i++)
		strcat(many, "a?");
	strcat(many, "$");
	CHECK(!finds(many, "aaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaaab"));
	return check_failures;
}
