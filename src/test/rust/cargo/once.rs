// a macro that gives another value each time it is run: its process's number
use proc_macro::{Literal, TokenStream, TokenTree};

#[proc_macro]
pub fn process(_: TokenStream) -> TokenStream {
    TokenTree::Literal(Literal::u32_suffixed(std::process::id())).into()
}
