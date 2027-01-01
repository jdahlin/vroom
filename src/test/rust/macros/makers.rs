/* A crate of procedural macros (reference.procedural-macros), of edition 2018;
   uses.rs is compiled with it.  (That it says what it is too changes
   nothing.) */
#![crate_type = "proc-macro"]
#![feature(proc_macro_quote, proc_macro_span)]

extern crate proc_macro;

use proc_macro::{
    quote, Delimiter, Group, Ident, Literal, Punct, Spacing, Span, TokenStream, TokenTree,
};

/* a constant of what the tokens are as text */
fn text_constant(name: &str, text: &str) -> TokenStream {
    format!("pub const {}: &str = {:?};", name, text).parse().unwrap()
}

fn first_name(item: &TokenStream) -> String {
    let mut is_next = false;
    for tree in item.clone() {
        if let TokenTree::Ident(name) = &tree {
            if is_next {
                return name.to_string();
            }
            is_next = name.to_string() == "struct" || name.to_string() == "fn";
        }
    }
    panic!("no name")
}

#[proc_macro]
pub fn stringified(input: TokenStream) -> TokenStream {
    TokenTree::from(Literal::string(&input.to_string())).into()
}

/* ... by way of its trees */
#[proc_macro]
pub fn collected(input: TokenStream) -> TokenStream {
    let again: TokenStream = input.into_iter().collect();
    TokenTree::from(Literal::string(&again.to_string())).into()
}

/* name = value: a function made of trees */
#[proc_macro]
pub fn function(input: TokenStream) -> TokenStream {
    let trees: Vec<TokenTree> = input.into_iter().collect();
    let site = Span::call_site();
    vec![
        TokenTree::Ident(Ident::new("const", site)),
        TokenTree::Ident(Ident::new("fn", site)),
        trees[0].clone(),
        TokenTree::Group(Group::new(Delimiter::Parenthesis, TokenStream::new())),
        TokenTree::Punct(Punct::new('-', Spacing::Joint)),
        TokenTree::Punct(Punct::new('>', Spacing::Alone)),
        TokenTree::Ident(Ident::new("u32", site)),
        TokenTree::Group(Group::new(Delimiter::Brace, trees[2].clone().into())),
    ]
    .into_iter()
    .collect()
}

/* the item as it is, and its text and the attribute's */
#[proc_macro_attribute]
pub fn described(arguments: TokenStream, item: TokenStream) -> TokenStream {
    let name = first_name(&item).to_uppercase();
    let mut all = text_constant(&format!("{}_ITEM", name), &item.to_string());
    all.extend(text_constant(&format!("{}_GIVEN", name), &arguments.to_string()));
    all.extend(item);
    all
}

/* a function with a receiver of one that has none */
#[proc_macro_attribute]
pub fn with_receiver(_: TokenStream, item: TokenStream) -> TokenStream {
    item.to_string().replace("()", "(&self)").parse().unwrap()
}

#[proc_macro_derive(Described, attributes(note))]
pub fn derive_described(item: TokenStream) -> TokenStream {
    let name = first_name(&item).to_uppercase();
    text_constant(&format!("{}_DERIVED", name), &item.to_string())
}

/* the sum of all: a variable of its own is none of the caller's */
#[proc_macro]
pub fn sum(input: TokenStream) -> TokenStream {
    let values: Vec<TokenTree> =
        input.into_iter().filter(|t| !matches!(t, TokenTree::Punct(_))).collect();
    quote!({
        let mut value = 0;
        $(value += $values;)*
        value
    })
}

/* a word that is a keyword from 2024 on */
#[proc_macro]
pub fn older_word(_: TokenStream) -> TokenStream {
    "const fn gen() -> u32 { 18 } const OLDER: u32 = gen();".parse().unwrap()
}

#[proc_macro]
pub fn source(input: TokenStream) -> TokenStream {
    let first = input.clone().into_iter().next().unwrap().span();
    let last = input.into_iter().last().unwrap().span();
    let all = first.join(last).unwrap().source_text().unwrap();
    TokenTree::from(Literal::string(&all)).into()
}

#[proc_macro]
pub fn wrong_text(_: TokenStream) -> TokenStream {
    let why = "a ) b".parse::<TokenStream>().unwrap_err().to_string();
    TokenTree::from(Literal::string(&why)).into()
}
