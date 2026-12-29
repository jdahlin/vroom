# the files that have the import before anything but directives share its analysis; each object is that of the file alone
build -j 1 --verify-shared
how
build
# one file alone is not shared
touch first.cpp
build
how
# an edited interface: its importers again
touch store.cppm
build -j 4 --verify-shared | sed 's|^\[[0-9]*.5\] ||' | LC_ALL=C sort # (they end in any order)
how
# an importer that does not compile
echo 'int broken = hidden();' >> first.cpp
build -k 0
build --no-share-headers -k 0
