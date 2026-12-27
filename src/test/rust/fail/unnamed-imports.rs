/* What `use` ends with has to be a name. */
mod a {
    pub mod b {}
    use self;
    use super;
    use crate::{self};
    use self::{self};
    use {self};
    use super::{self as above};
    use self as here;
    use crate::a::{self};
}
use a::b::{self};

fn main() {}
