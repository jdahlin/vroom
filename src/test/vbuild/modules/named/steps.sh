# no dyndep file: the command names the module file.  A source that the build makes shares nothing
build -j 1 --verify-shared
how
# an edited interface: its importers again
echo 'export int more();' >> store.cppm
build -j 1 --verify-shared
how
