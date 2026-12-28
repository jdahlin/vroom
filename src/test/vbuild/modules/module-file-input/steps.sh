# a unit compiled from its module file, as from its source
build -j 1 from-file.o from-source.o
cmp from-file.o from-source.o && echo the same object
build damaged.o
