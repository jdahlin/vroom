/* Whether a type of many parts has a trait, where a part of each part is not known
yet: asked once for each and not again for each level, which would take minutes. */

trait Source {
    type Item;
}

struct Numbers;

impl Source for Numbers {
    type Item = i32;
}

trait Parser {
    type Input: Source;
    type Output;
    fn parse(self, input: Self::Input) -> Option<(Self::Output, Self::Input)>;
    fn chain<P>(self, p: P) -> Chain<Self, P>
    where
        Self: Sized,
    {
        Chain(self, p)
    }
}

struct Token<T: Source>(T::Item);

impl<T: Source> Parser for Token<T> {
    type Input = T;
    type Output = T::Item;
    fn parse(self, input: T) -> Option<(T::Item, T)> {
        Some((self.0, input))
    }
}

struct Chain<L, R>(L, R);

impl<L: Parser, R: Parser<Input = L::Input>> Parser for Chain<L, R> {
    type Input = L::Input;
    type Output = (L::Output, R::Output);
    fn parse(self, input: L::Input) -> Option<(Self::Output, L::Input)> {
        let (first, left) = self.0.parse(input)?;
        let (second, left) = self.1.parse(left)?;
        Some(((first, second), left))
    }
}

fn last<S: Source<Item = i32>>(source: S) -> i32 {
    let made = Chain(Token(0), Token(1))
        .chain(Chain(Token(2), Token(3)))
        .chain(Chain(Token(4), Token(5)))
        .chain(Chain(Token(6), Token(7)))
        .chain(Chain(Token(8), Token(9)))
        .chain(Chain(Token(10), Token(11)))
        .chain(Chain(Token(12), Token(13)))
        .chain(Chain(Token(14), Token(15)))
        .chain(Chain(Token(16), Token(17)))
        .chain(Chain(Token(18), Token(19)))
        .parse(source);
    match made {
        Some(((_, (first, second)), _)) => first * 100 + second,
        None => 0,
    }
}

fn main() {
    assert!(last(Numbers) == 1819);
}
