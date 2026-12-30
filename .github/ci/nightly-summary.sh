#!/bin/bash
# A night's result as Markdown, against the scheduled night before it: nightly-summary.sh RUN_ID  (gh and jq; also by hand)
# A failure is a job and a test that `vtest --tests` names in its log, with the suite when
# the test runs several, or the job alone when the log names none.
set -euo pipefail
run=$1
dir=$(mktemp -d)
trap 'rm -rf "$dir"' EXIT
repo=$(gh repo view ${GH_REPO:+"$GH_REPO"} --json nameWithOwner --jq .nameWithOwner)

# RUN NAME: NAME.jobs has "conclusion<TAB>job", NAME.failed the sorted "job: test" lines
read_run() {
  gh api --paginate "repos/$repo/actions/runs/$1/jobs?per_page=100" --jq '.jobs[]' |
    jq -r 'select(.conclusion != null and .name != "release" and .name != "summary") | [.conclusion, .id, .name] | @tsv' > "$dir/$2.all"
  cut -f 1,3 "$dir/$2.all" > "$dir/$2.jobs"
  : > "$dir/$2.unsorted"
  while IFS=$'\t' read -r conclusion id name; do
    [ "$conclusion" = failure ] || continue
    gh api "repos/$repo/actions/jobs/$id/logs" > "$dir/log" 2> "$dir/error" || : > "$dir/log"
    sed 's/\x1b\[[0-9;]*m//g; s/^[^ ]* //' "$dir/log" | awk '
      function flush() { if (test != "" && !named) print test }
      $1 ~ /^[0-9]+\/[0-9]+$/ { flush(); test = ""; named = 0 }
      $1 ~ /^[0-9]+\/[0-9]+$/ && $3 ~ /^\*\*\*(Failed|Timeout|Exception)/ { test = $2; next }
      # the suites that failed in a test which runs several: vtest'"'"'s own summary, and ci-tests.cmake'"'"'s loop
      test != "" && /^FAILED  [^ ]+/ { print test " (" $2 ")"; named = 1 }
      test != "" && /^failed:( [^ ]+)+$/ { for (i = 2; i <= NF; i++) print test " (" $i ")"; named = 1 }
      END { flush() }' | sort -u > "$dir/tests"
    [ -s "$dir/tests" ] || echo 'the job itself' > "$dir/tests"
    while read -r test; do echo "$name: $test"; done < "$dir/tests" >> "$dir/$2.unsorted"
  done < "$dir/$2.all"
  LC_ALL=C sort -u "$dir/$2.unsorted" > "$dir/$2.failed"
}

section() { # TITLE FILE
  echo
  echo "### $1: $(wc -l < "$2")"
  echo
  sed 's/^/- /' "$2"
}

this=$(gh api "repos/$repo/actions/runs/$run")
sha=$(jq -r .head_sha <<< "$this")
read_run "$run" now
before=$(gh api "repos/$repo/actions/workflows/nightly.yml/runs?event=schedule&status=completed&per_page=100" |
  jq -c --argjson this "$this" '[.workflow_runs[] | select(.created_at < $this.created_at)] | max_by(.created_at) // empty')
if [ -n "$before" ]; then
  read_run "$(jq -r .id <<< "$before")" old
else
  : > "$dir/old.failed"
  : > "$dir/old.jobs"
fi

# what failed before and does not now is fixed only when its job gave a result this time
ran() { awk -F '\t' '$1 == "success" || $1 == "failure" { print $2 }' "$dir/$1.jobs"; }
ran now > "$dir/now.ran"
ran old > "$dir/old.ran"
of_jobs() { awk -F ': ' 'NR == FNR { ran[$0] = 1; next } $1 in ran' "$1" -; }
not_of_jobs() { awk -F ': ' 'NR == FNR { ran[$0] = 1; next } !($1 in ran)' "$1" -; }
export LC_ALL=C
comm -23 "$dir/now.failed" "$dir/old.failed" > "$dir/added"
of_jobs "$dir/old.ran" < "$dir/added" > "$dir/new"
not_of_jobs "$dir/old.ran" < "$dir/added" > "$dir/unknown"
comm -12 "$dir/now.failed" "$dir/old.failed" > "$dir/still"
comm -13 "$dir/now.failed" "$dir/old.failed" | of_jobs "$dir/now.ran" > "$dir/fixed"
awk -F '\t' '$1 != "success" && $1 != "failure" { print $2 " (" $1 ")" }' "$dir/now.jobs" | sort > "$dir/none"

echo "## Nightly of ${sha:0:10}"
echo
if [ -n "$before" ]; then
  echo "Compared with [the night of $(jq -r '.created_at[:10]' <<< "$before")]($(jq -r .html_url <<< "$before")), $(jq -r '.head_sha[:10]' <<< "$before")."
else
  echo "There is no earlier night to compare with."
fi
section "Newly broken" "$dir/new"
section "Broken, in jobs that gave no result the night before" "$dir/unknown"
section "Still broken" "$dir/still"
section "No result" "$dir/none"
section "Fixed" "$dir/fixed"
if [ -n "$before" ]; then
  # (the API gives the oldest 250 commits: more are cut off)
  gh api --paginate "repos/$repo/compare/$(jq -r .head_sha <<< "$before")...$sha" --jq '.commits[].commit.message' |
    sed -nE 's/^Merge pull request #([0-9]+) from (.*)/#\1 \2/p' | awk '!seen[$0]++' > "$dir/landed"
  section "Landed in between" "$dir/landed"
fi
