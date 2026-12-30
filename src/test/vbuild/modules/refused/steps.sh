# a dyndep file that leaves an edge out, makes a cycle, or is none
cat > graph <<'END'
ninja_dyndep_version = 1
build one: dyndep
END
build
cat > graph <<'END'
ninja_dyndep_version = 1
build one | one.more: dyndep | two.more
build two | two.more: dyndep | one.more
END
build
echo 'build one: dyndep' > graph
build
rm graph
build
cat > graph <<'END'
ninja_dyndep_version = 1
build one: dyndep | more
build two: dyndep
END
touch more
build
