/* the closure that is hidden behind the result has a call of the function in
   it: its captures are found without looking for them in itself */
fn once<I, F: Fn(I) -> I>(of: F) -> impl Fn(I) -> I {
    move |i| of(i)
}
trait Parser<I> {}
impl<T: Fn(I) -> I, I> Parser<I> for T {}
fn held<I, P: Parser<I>>(_: Option<P>) -> impl Fn(I) -> I {
    |i| i
}
fn first<T, F: Fn() -> T>(_: F) -> Option<T> {
    None
}
fn of_itself<'c>() -> impl Parser<&'c str> {
    move |input| held(first(|| kept(of_itself())))(input)
}
fn kept<I, F>(_: F) -> impl Fn(I) -> I {
    |i| i
}

fn main() {
    println!("{}", once(|a: i32| a + 1)(1));
    let _made = of_itself();
}
