export module w;
export inline int cast(double d) { return (int)d; }
export template <class T> int cast_of(T d) { return (int)d; }
export inline int not_called(double d) { return (int)d; }
