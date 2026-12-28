/* What an attribute's value may be, the names that it gives, and what
   #[doc(...)] says. */
#![doc(alias = "crate")]

macro_rules! documented {
    ($text:expr) => {
        #[doc = $text]
        struct Documented;
    };
}
documented!((concat!("a", "b")));
documented!("a" + "b");
documented!(concat!("not", " wrong"));

#[must_use = 1u8]
fn suffixed() {}

#[must_use::skip]
fn path() {}

#[unsafe(export_name = "")]
fn unnamed() {}

unsafe extern "C" {
    #[link_name = "a\0b"]
    fn cut();
}

#[allow(two-words)]
fn worded() {}

#[doc(alias = "a\tb", alias("Shape", "round", "round "), inline)]
#[doc(no_inline)]
struct Shape;

#[doc(keyword = "match")]
fn keyword() {}

#[doc(alias = "text")]
impl Shape {}

fn bounded<T>()
where
    #[doc = "text"]
    T: Copy,
{
}

fn main() {}
