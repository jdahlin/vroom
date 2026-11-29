// std: c++20
// [over.over]/1: a function template's name given for a parameter const E &,
// E an enumeration or arithmetic type, converts to nothing: that candidate is
// not viable (std::cout << std::endl beside operator<<(ostream &, const E &))
struct stream {
	int n = 0;
	stream &operator<<(stream &(*manipulator)(stream &))
	{
		return manipulator(*this);
	}
};

template <class C> stream &end_line(stream &s)
{
	s.n += static_cast<int>(sizeof(C));
	return s;
}

enum class mode { normal };

stream &operator<<(stream &s, const mode &)
{
	s.n += 100;
	return s;
}

stream &operator<<(stream &s, const long &v)
{
	s.n += static_cast<int>(v);
	return s;
}

int main()
{
	stream out;
	out << mode::normal << end_line<char>;
	out << end_line<int>;
	return out.n != 105;
}
