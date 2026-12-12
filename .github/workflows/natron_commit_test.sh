#!/bin/bash
# Unit test of natron_commit.sh with a fake NatronRenderer and a local git repository (no Natron,
# no network): the commit and its date in the log, the job summary and the step output, a notice
# for a recent commit that isn't the run's, a warning for an old one or one that can't be found,
# nothing for the run's own commit, an error when -v gives no commit, --sha, and the fetch of a
# commit that a shallow clone (as actions/checkout makes) doesn't have. Run it after changing
# natron_commit.sh: .github/workflows/natron_commit_test.sh
set -euo pipefail

script=$(cd "$(dirname "$0")" && pwd)/natron_commit.sh
tmp=$(mktemp -d)
trap 'rm -rf "$tmp"' EXIT
failed=0

repo=$tmp/repo
git init -q "$repo"
commit() {  # commit DATE: a commit of that date in $repo; prints its sha
    GIT_COMMITTER_DATE="$1" GIT_AUTHOR_DATE="$1" git -C "$repo" -c user.name=t -c user.email=t@t \
        -c commit.gpgsign=false commit -q --allow-empty -m "at $1"
    git -C "$repo" rev-parse HEAD
}
old=$(commit "2020-01-02T12:00:00Z")
new=$(commit "$(date -u +%Y-%m-%dT%H:%M:%SZ)")
unknown=0123456789abcdef0123456789abcdef01234567

fake() {  # fake SHA: a NatronRenderer whose -v gives that commit (none for "")
    printf '#!/bin/bash\necho "Natron version 2.6 %s on branch RB-2.6"\n' "${1:+at commit $1}" > "$tmp/NatronRenderer"
    chmod +x "$tmp/NatronRenderer"
}

# check NAME RUN_SHA EXPECTED_STATUS REGEX...: runs the script on $tmp/NatronRenderer (or $commit_arg
# if set) and $git_dir; each REGEX must match its output, each !REGEX must not
commit_arg="" git_dir=$repo
check() {
    local name=$1 run_sha=$2 expected=$3 status=0 out re
    shift 3
    : > "$tmp/summary.md"
    : > "$tmp/output.txt"
    out=$(GITHUB_SHA=$run_sha GITHUB_STEP_SUMMARY=$tmp/summary.md GITHUB_OUTPUT=$tmp/output.txt \
        GITHUB_SERVER_URL=https://github.com GITHUB_REPOSITORY=NatronGitHub/Natron \
        "$BASH" "$script" "${commit_arg:-$tmp/NatronRenderer}" "$git_dir" "Soaked Natron" "natron_testing" \
        "the soak scripts are not of %s" 2>&1) || status=$?
    local ok=true
    [ "$status" = "$expected" ] || ok=false
    for re in "$@"; do
        case "$re" in
            '!'*) ! echo "$out" | grep -Eq "${re#!}" || ok=false ;;
            *) echo "$out" | grep -Eq "$re" || ok=false ;;
        esac
    done
    if $ok; then
        echo "PASS $name"
    else
        echo "FAIL $name (status $status, expected $expected)"; echo "$out" | sed 's/^/  /'
        failed=1
    fi
}

fake "$new"
check "the run's own commit" "$new" 0 "^Soaked Natron: \[${new:0:10}\]\(https://github.com/NatronGitHub/Natron/commit/$new\) of $(date -u +%Y-%m-%d) \(natron_testing\)$" '!::(notice|warning)::'
grep -qx "Soaked Natron: \[${new:0:10}\](https://github.com/NatronGitHub/Natron/commit/$new) of $(date -u +%Y-%m-%d) (natron_testing)" "$tmp/summary.md" \
    || { echo "FAIL the job summary: $(cat "$tmp/summary.md")"; failed=1; }
grep -qx "sha=$new" "$tmp/output.txt" || { echo "FAIL the step output: $(cat "$tmp/output.txt")"; failed=1; }

check "a recent commit, not the run's" "$old" 0 "^::notice::Soaked Natron is of ${new:0:10} \([0-9-]+\), not of the run's commit ${old:0:10}: the soak scripts are not of ${new:0:10}$"

fake "$old"
check "an old commit" "$new" 0 "of 2020-01-02 \(natron_testing\)$" "^::warning::Soaked Natron is of ${old:0:10} \(2020-01-02\).*\(more than a week old\)$"

fake "$unknown"
check "a commit that can't be fetched" "$new" 0 "of an unknown date" "^::warning::.*could not fetch\)$"

fake ""
check "no commit" "$new" 1 "^::error::.* -v gives no commit$"

# a source build: --sha, not -v (whose commit is a placeholder in CMake builds)
fake "$unknown"
commit_arg="--sha=$old"
check "--sha" "$new" 0 "^Soaked Natron: \[${old:0:10}\].* of 2020-01-02 \(natron_testing\)$" '!0123456789'
commit_arg="--sha=1234"
check "--sha, not a full SHA" "$new" 1 "^::error::--sha=1234 is not a full commit SHA$"
commit_arg=""

# a shallow clone of the repository, as actions/checkout makes them: the old commit is fetched
git clone -q --depth=1 "file://$repo" "$tmp/clone"
if git -C "$tmp/clone" cat-file -e "$old^{commit}" 2> /dev/null; then
    echo "FAIL the shallow clone has the old commit"; failed=1
fi
git_dir=$tmp/clone
fake "$old"
check "an old commit, fetched into a shallow clone" "$new" 0 "of 2020-01-02 \(natron_testing\)$" "more than a week old"
fake "$unknown"
check "a commit that the origin of a shallow clone doesn't have" "$new" 0 "of an unknown date" "could not fetch\)$"
git_dir=$repo

if [ "$failed" != 0 ]; then echo "natron_commit_test.sh: FAILED"; exit 1; fi
echo "natron_commit_test.sh: all passed"
