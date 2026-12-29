/* a module's file cannot be looked for from inside a block */
fn main() {
    mod missing;
    mod here {
        pub fn f() {}
    }
    here::f();
}
