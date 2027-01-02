# $IN_COMMENT
OURS=1
for EACH in a b; do echo "$EACH ${OURS:-2} \$ESCAPED $1"; done
DEFAULTED=${DEFAULTED:-3}
echo "$SH_ADDED" "$TMPDIR"
