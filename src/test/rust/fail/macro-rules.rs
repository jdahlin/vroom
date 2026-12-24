// a definition: the first error in a file ends its items
macro_rules! fine { ($a:expr $(, $b:ident)* $(;)?) => { $a }; }
macro_rules! empty_repetition { ($($v:vis)*) => { 1 }; }
