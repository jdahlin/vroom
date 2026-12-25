/* `?` and `for` of what does not convert */
mod try_convert {
    struct A; struct B;
    fn f() -> Result<u8, A> { Err(A) }
    fn g() -> Result<u8, B> { let x = f()?; Ok(x) }
    fn h() -> Option<u8> { let x = f()?; Some(x) }
    fn i() -> Result<u8, A> { let x = Some(1)?; Ok(x) }
    fn j() -> u8 { f()?; 1 }
    pub fn main() { 5?; }
}
mod into_iterator {
    struct S;
    pub fn main() { for x in S { } for y in 5 { } }
}
fn main() {}
