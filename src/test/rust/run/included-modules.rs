/* include! in an item's place: its macros are known behind it, and its modules'
   files are beside the file that is included */
include!("included-modules/deep/items.rs");

/* the file says that the module is not there: the name is free */
#[path = "included-modules/left_out.rs"]
mod chosen;
mod chosen {
    pub fn name() -> &'static str {
        "chosen"
    }
}

/* the macros that it calls by their names are the crate's */
#[macro_export(local_inner_macros)]
macro_rules! outer_call {
    () => {
        inner_call!()
    };
}
mod apart {
    pub fn called() -> i32 {
        crate::outer_call!()
    }
    mod names {
        #[macro_export]
        macro_rules! inner_call {
            () => {
                12
            };
        }
    }
}

fn main() {
    println!("{}", twice!(21));
    println!("{}", beside::name());
    println!("{}", chosen::name());
    println!("{}", apart::called());
}
