# module units share the units they import, whatever their global module fragments have and whichever module files
# their commands name; each object and depfile is that of the file alone
build -j 1 --verify-shared | sed 's|^\[[0-9]*.7\] ||' | LC_ALL=C sort # (they end in any order)
how
# one that does not import what it names
sed -i 's|^import :sort;||' order.cpp
echo '// again' >> add.cpp
build -j 1 -k 0 2>&1 | grep -v '^\[' | LC_ALL=C sort
build -j 1 -k 0 --no-share-headers 2>&1 | grep -v '^\[' | LC_ALL=C sort
