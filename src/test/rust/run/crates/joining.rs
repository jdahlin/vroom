/* names no other crate: `&String` is still taken as `&str` here */
pub fn join(a: &String) -> String {
    "[".to_string() + a + "]"
}
