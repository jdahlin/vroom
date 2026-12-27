/* stringify! lays tokens out in lines as rustc does it: blanks, margins and
   documentation comments. */
macro_rules! e { ($e:expr, $t:ty, $i:ident, $l:tt, $b:block, $s:stmt, $p:pat) => { concat!(stringify!($e), "|", stringify!($e, $t; $i.$l), "|", stringify!({$e}), stringify!($b $s; $p => $t), "\n") } }
macro_rules! tt { ($($t:tt)*) => { stringify!($($t)*) } }
macro_rules! s { ($($t:tt)*) => { concat!(stringify!($($t)*), "\n----\n", tt!($($t)*), "\n====\n") } }
fn main() {
 print!("{}", e!(a+b*c, Vec<u8>, foo, 1, { x; y }, let a=1, Some(_)));
 print!("{}", e!(-1, &'a mut [T; 3], foo, 'c', {}, f(x) , &x|y));
 print!("{}", s!(fn main(){let x=1;println!("{}",x);}));
 print!("{}", s!(struct A{a:u8,b:Vec<Vec<u8>>} impl A{} ));
 print!("{}", s!(impl<'a, T: ToTokens> ToTokens for &'a T {
            fn to_tokens(&self, tokens: &mut TokenStream) { (**self).to_tokens(tokens) } } ));
 print!("{}", s!(match x { A => { foooooooooooooooooooooooo(aaaaaaaaaaaaaaaaaaaaaaaaaaaa, bbbbbbbbbbbbbbbbbbbbbbbbbb, ccccccccccccccccc) } B => {}, _ => [1,2,3,4,5,6,7,8,9,10,11,12,13,14,15,16,17,18,19,20,21,22,23,24,25,26,27,28,29,30,31,32,33,34,35] }));
 print!("{}", s!( a . b , c ; d ! e ! ( x ) if ( a ) fn ( b ) pub ( crate ) Self ( x ) # [ a ] . . 1 . 0 x . 0 r#fn ( a ) 'a ' ' "s" {  } { a } ( ) [ ] ));
 print!("{}", s!(/// doc "x"
   fn a() {} /** more */ fn b() { //! inner
   }));
 print!("{}", s!(#[doc = "a very long documentation string that goes past the margin of the line by itself"] #[derive(Debug, Clone)] pub struct Foo { pub(crate) a: std::collections::HashMap<String, Vec<u8>>, b: u8 }));
}
