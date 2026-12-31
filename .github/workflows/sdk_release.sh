#!/bin/bash
# Archives on GitHub releases with a retention rule, and the build keys of weekly runs: the build
# SDKs and the weekly packages (NatronGitHub/Natron#2156). The same file is used, unchanged, by
# Natron and the openfx* repositories: the release tags, the asset names and the platform and
# architecture keys are all arguments. gh reads GH_TOKEN, and GH_REPO (default:
# GITHUB_REPOSITORY), from the environment.
#
#   sdk_release.sh [-R OWNER/REPO] COMMAND ...   (-R: the repository of the releases, for gh)
#
#   sdk_release.sh upload [-t TITLE] [-N NOTES] [-b BUILD_NAME -a NAME [-s OLD=NEW]...] TAG FILE...
#       Upload each FILE and its FILE.sha256 (sha256sum format) to the release TAG, replacing the
#       assets of the same name. A missing TAG is created as a pre-release, with TITLE and NOTES,
#       its tag at the head of the default branch; if that fails, the script stops with the command
#       that creates it by hand. A FILE larger than GitHub's 2 GiB asset limit is uploaded in parts,
#       FILE.partaa, FILE.partab, ... (split), which download joins. With -b and -a, every FILE
#       is BUILD_NAME<suffix> and is uploaded as NAME<suffix>, where -s replaces the suffix OLD
#       with NEW (e.g. -s -unit_tests_failures.zip=-tests-failures.zip). Each FILE replaces its
#       asset as replace does, its .sha256 last.
#   sdk_release.sh replace TAG FILE...
#       Upload each FILE to the existing release TAG as the asset of its name, replacing it without
#       ever leaving it missing for the length of an upload (gh release upload --clobber deletes it
#       first: a failed or cancelled upload left no asset of that name). A FILE whose name TAG
#       has is uploaded as uploading-<run>-<name> first (<run>: GITHUB_RUN_ID, else the process
#       id); once all are up, each old asset is renamed replaced-<run>-<name>, each new one gets
#       its name (REST API: PATCH of the asset), and the old ones are deleted. The FILEs that TAG
#       doesn't have are uploaded under their names. The .sha256 FILEs are uploaded after the
#       others, renamed aside first and renamed into place last. If a rename fails, every rename
#       is undone: the old assets keep their names, the new ones stay uploading-<run>-<name>. If the
#       old ones can't be deleted at the end, it warns and succeeds: the new ones are in place. The
#       uploading- and replaced- assets of an earlier replace of the same names (one that failed or
#       was cancelled) are deleted first: two replaces of the same names must not run at once (the
#       publishing jobs are serialized by their concurrency groups).
#   sdk_release.sh prune [-n] [-S [-x]] [-u ERE] [-d DAYS] [-K KEEP] [-k ID]... TAG PREFIX...
#       Delete the archives of TAG uploaded more than DAYS (30) days ago, except the KEEP (2)
#       newest complete archives of each PREFIX (one platform and architecture, e.g.
#       natron-sdk-macos-arm64-) and the archives ID. An archive is a set of assets, all named
#       PREFIX<id><suffix>, where <id> is the longest match of the extended regular expression
#       ERE (default: up to the first dot, [^.]+) and <suffix> is empty or starts with "." or
#       "-": e.g. <key>.tar.zst with its parts and its .sha256, or <date>-<sha>.dmg with its
#       .sha256 and its -tests.txt (ERE: the dated ids below). Its date is the newest of their
#       upload dates, and its ID is PREFIX<id>. An asset belongs to the longest PREFIX that its
#       name starts with; the assets that match no PREFIX and ERE are never deleted. On a
#       release that also has stable names (e.g. PREFIX-latest.tar.xz, or natron_testing's),
#       always give an ERE that only dated ids match, e.g. the weekly
#       [0-9][0-9][0-9][0-9][0-9][0-9][0-9][0-9]-[0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f][0-9a-f]+
#       (<YYYYMMDD>-<sha>; no {n} intervals: mawk), or [0-9]+-[0-9]+ for <date>-<n> versions,
#       which also keeps a longer prefix out (natron_package_repo-clangarm64-... never matches
#       natron_package_repo- with it). An archive is complete when each of its files (whole or
#       in parts) has its .sha256 (uploaded last, deleted first). -n: print what would be
#       deleted, delete nothing. -S: instead, list the archives that have no <ID>.SOURCES.txt
#       asset (the directions to their source, which the archives published before them lack),
#       whatever their date and however few the archives of their PREFIX, except the -k IDs; a
#       dry run, unless -x is given, which deletes them, and which refuses to run without -k (the
#       pinned archives: sdk-source-mirror.rst gives the commands that list them).
#   sdk_release.sh find [-u ERE] TAG PREFIX
#       Print "<upload date> <ID>" of the complete archives of PREFIX on TAG, newest first
#       (nothing if TAG doesn't exist or can't be read).
#   sdk_release.sh ids [-u ERE] PREFIX...
#       Print the IDs of the archives of the file names on stdin (e.g. of the files to upload).
#   sdk_release.sh download [-s SHA256] TAG NAME DIR
#       Download the asset NAME of TAG (joining its parts) into DIR/NAME and check it against
#       NAME.sha256, with retries. -s: NAME.sha256 must also be SHA256 (e.g. the one that a pin
#       records), compared before the download: the archive is still read only once.
#   sdk_release.sh key [-i INPUTS_FILE] [NAME=VALUE...]
#       Print the build key: the SHA-256 of the sorted NAME=VALUE lines (the arguments, or else
#       the lines of stdin), and write those lines to INPUTS_FILE. The NAME=VALUEs are everything
#       that goes into the package: its commit, the commits of its dependencies, its SDK key, ...
#       It is published as <ID>-build-key.txt, and the lines as <ID>-build-inputs.txt.
#   sdk_release.sh unchanged [-u ERE] TAG PREFIX KEY
#       Exit status 0 if the newest archive of PREFIX on TAG has an <ID>-build-key.txt whose
#       first line is KEY, printing "unchanged since <its upload date> (<KEY>): <ID> on TAG",
#       else 1 (also when there is no such archive or key).
#   sdk_release.sh keep NAME COMMIT
#       Keep COMMIT, the commit that the directions to the source of the archive NAME name (its
#       <NAME>.SOURCES.txt), reachable once the branch that built it is rebased or deleted: the
#       lightweight tag sdk/NAME at COMMIT, made (REST API) unless it is there already. Fails,
#       printing the commands that make it by hand, if it can't be made, or if sdk/NAME is at
#       another commit. GitHub refuses (HTTP 403) a tag that GITHUB_TOKEN makes at a commit whose
#       .github/workflows differ from the default branch's (see upload): GH_TOKEN then needs the
#       workflows permission. An annotated tag counts as the commit it points to. NAME is a letter
#       or digit, then letters, digits, ".", "_" and "-". The tag is never deleted (prune deletes assets only).
#   sdk_release.sh keep-all TAG...
#       keep for every <NAME>.SOURCES.txt asset of each release TAG, at the commit that ends its
#       first line ("..., commit <sha>:", the SDKs' directions to their source): the tags of the
#       archives published before keep existed. Fails if one fails, after trying all.
#
# For the tests (sdk_release_test.sh): SDK_RELEASE_ASSETS is a file of "<upload date> <name>"
# lines used instead of the assets of TAG, SDK_RELEASE_NOW the current time (seconds since the
# epoch), and SDK_RELEASE_FILES a directory that unchanged and keep-all read the assets from
# instead of TAG.
set -euo pipefail

# the defaults of prune -d and -K
RETENTION_DAYS=30
KEEP_NEWEST=2
# below GitHub's limit of 2 GiB per release asset
PART_BYTES=$((1900 * 1024 * 1024))

if [ -z "${GH_REPO:-}" ] && [ -n "${GITHUB_REPOSITORY:-}" ]; then export GH_REPO=$GITHUB_REPOSITORY; fi

usage() { sed -n '2,/^set -e/{/^#/p;}' "$0"; exit 2; }

# "<upload date> <name>" of each asset of the release $1 (ISO 8601 UTC dates, which sort as
# strings); fails if the release doesn't exist
assets() {
    if [ -n "${SDK_RELEASE_ASSETS:-}" ]; then cat "$SDK_RELEASE_ASSETS"; return; fi
    gh release view "$1" --json assets --jq '.assets[] | "\(.createdAt) \(.name)"'
}

# "<id> <name>" of each asset of the release $1 (<id>: the REST API's id of the asset)
asset_ids() {
    gh release view "$1" --json assets --jq '.assets[] | "\(.apiUrl | sub(".*/"; "")) \(.name)"'
}

# rename_asset ID NAME: rename the asset ID (of the repository of gh: GH_REPO), with retries
rename_asset() {
    local i
    for i in 1 2 3; do
        gh api -X PATCH "repos/{owner}/{repo}/releases/assets/$1" -f "name=$2" > /dev/null && return 0
        echo "renaming the asset $1 to $2 failed (attempt $i)" >&2
        # (SDK_RELEASE_RETRY_SECONDS: for the tests)
        sleep "${SDK_RELEASE_RETRY_SECONDS:-10}"
    done
    return 1
}

# delete_asset TAG NAME: delete the asset NAME of TAG, with retries (a deletion that GitHub answers
# with an error may have been done: an asset that is gone is deleted)
delete_asset() {
    local i list
    for i in 1 2 3; do
        gh release delete-asset "$1" "$2" -y && return 0
        echo "deleting the asset $2 of $1 failed (attempt $i)" >&2
        sleep "${SDK_RELEASE_RETRY_SECONDS:-10}"
        list=$(asset_ids "$1") && ! awk -v n="$2" '$2 == n { f = 1 } END { exit !f }' <<< "$list" && return 0
    done
    return 1
}

# replace TAG FILE...: see replace in the usage above
replace_assets() {
    local tag=$1 run=${GITHUB_RUN_ID:-$$} stage list f n a id staged='' failed='' aside='' placed='' sums=() others=()
    shift
    list=$(asset_ids "$tag")
    for f in "$@"; do
        n=$(basename "$f")
        # what an earlier replace of this name left
        awk -v n="$n" '{ s = $2 } sub(/^(uploading|replaced)-[0-9]+-/, "", s) && s == n { print $2 }' <<< "$list" |
            while read -r a; do echo "deleting $a (left by an earlier replace)"; delete_asset "$tag" "$a"; done
    done
    # (made after the deletions above, and removed on every failure below, so that nothing is left in it)
    stage=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/sdk_release_replace.XXXXXX")
    for f in "$@"; do
        n=$(basename "$f")
        if awk -v n="$n" '$2 == n { f = 1 } END { exit !f }' <<< "$list"; then
            # (a hard link: the parts of an SDK are almost 2 GB each)
            ln "$f" "$stage/uploading-$run-$n" 2> /dev/null || cp "$f" "$stage/uploading-$run-$n" || {
                rm -rf "$stage"
                return 1
            }
            staged="$staged $n"
            f=$stage/uploading-$run-$n
        fi
        case $n in *.sha256) sums+=("$f") ;; *) others+=("$f") ;; esac
    done
    # the .sha256 after the files that they check
    # (a failed upload removes the staged copies too, before it fails)
    if ! { [ ${#others[@]} = 0 ] || gh release upload "$tag" --clobber "${others[@]}"; } ||
        ! { [ ${#sums[@]} = 0 ] || gh release upload "$tag" --clobber "${sums[@]}"; }; then
        rm -rf "$stage"
        return 1
    fi
    rm -rf "$stage"
    [ -n "$staged" ] || return 0
    list=$(asset_ids "$tag")
    id_of() { awk -v n="$1" '$2 == n { print $1; exit }' <<< "$list"; }
    # the old ones aside, the .sha256 first; then the new ones into place, the .sha256 last (one
    # name per word: asset names have no spaces). The first failure stops both, and rolls all of
    # them back: the new ones placed so far go back to uploading-<run>-<name>, and every old one
    # gets its name again, so that the files of the release (an archive's parts, its .sha256, the
    # results of a run) all stay those of one upload.
    # shellcheck disable=SC2086
    for n in $(printf '%s\n' $staged | awk '{ print ($0 ~ /\.sha256$/ ? 0 : 1), $0 }' | sort -s -k1,1 | cut -d' ' -f2); do
        if rename_asset "$(id_of "$n")" "replaced-$run-$n"; then aside="$aside $n"; else failed=$n; break; fi
    done
    if [ -z "$failed" ]; then
        # shellcheck disable=SC2086
        for n in $(printf '%s\n' $staged | awk '{ print ($0 ~ /\.sha256$/ ? 1 : 0), $0 }' | sort -s -k1,1 | cut -d' ' -f2); do
            id=$(id_of "uploading-$run-$n")
            if [ -n "$id" ] && rename_asset "$id" "$n"; then placed="$placed $n"; else failed=$n; break; fi
        done
    fi
    if [ -n "$failed" ]; then
        # (the ids are those of the lists: the new asset's is that of uploading-<run>-<name>, the
        # old one's that of <name>)
        local left=''
        # shellcheck disable=SC2086
        for n in $placed; do rename_asset "$(id_of "uploading-$run-$n")" "uploading-$run-$n" || left="$left $n (new file)"; done
        # shellcheck disable=SC2086
        for n in $aside; do rename_asset "$(id_of "$n")" "$n" || left="$left $n (now replaced-$run-$n)"; done
        if [ -z "$left" ]; then
            echo "Error: could not replace $failed on the release $tag${GH_REPO:+ of $GH_REPO}: the old assets were put back; the new ones stay as uploading-$run-<name> until the next replace of these names deletes them" >&2
        else
            echo "Error: could not replace $failed on the release $tag${GH_REPO:+ of $GH_REPO}, and could not put back:$left; the other old assets were put back, the new ones stay as uploading-$run-<name>; the next replace of these names fixes them" >&2
        fi
        return 1
    fi
    # shellcheck disable=SC2086
    for n in $staged; do
        delete_asset "$tag" "replaced-$run-$n" ||
            echo "::warning::could not delete replaced-$run-$n on the release $tag: delete it by hand (the next replace of $n does it too, but a dated name is not replaced again)" >&2
    done
}

# the ISO 8601 UTC date $1 seconds since the epoch (GNU date on Linux and MSYS2, BSD date on macOS)
iso_date() { date -u -d "@$1" +%Y-%m-%dT%H:%M:%SZ 2> /dev/null || date -u -r "$1" +%Y-%m-%dT%H:%M:%SZ; }

sha256() { if command -v sha256sum > /dev/null; then sha256sum "$@"; else shasum -a 256 "$@"; fi; }

# The archives of the "<date> <name>" lines on stdin, with $1 the ERE of the ids and the other
# arguments the PREFIXes. With ASSETS=1, "<ID> <name>" for each asset of an archive; else one
# "<date> <ID> <complete: yes or no> <PREFIX>" line per archive, newest first. The lines that
# match no PREFIX are dropped.
archives() {
    local ere=$1; shift
    awk -v ere="$ere" -v prefixes="$*" -v list_assets="${ASSETS:-0}" '
        BEGIN { n = split(prefixes, p, " ") }
        NF == 2 {
            date = $1; name = $2; best = ""
            for (i = 1; i <= n; i++)
                if (index(name, p[i]) == 1 && length(p[i]) > length(best)) best = p[i]
            rest = substr(name, length(best) + 1)
            if (best == "" || !match(rest, "^(" ere ")")) next
            # the id ends the name, or is followed by "." or "-"
            after = substr(rest, RLENGTH + 1, 1)
            if (after != "" && after != "." && after != "-") next
            id = best substr(rest, 1, RLENGTH)
            if (list_assets) { print id, name; next }
            # the file of the asset: without .sha256 or .partXX
            file = name; sum = sub(/\.sha256$/, "", file); sub(/\.part[a-z][a-z]$/, "", file)
            if (!(id in prefix)) { prefix[id] = best; newest[id] = date }
            if (date > newest[id]) newest[id] = date
            files[id SUBSEP file] = 1
            if (sum) sums[id SUBSEP file] = 1
            else data[id SUBSEP file] = 1
        }
        END {
            if (list_assets) exit
            # complete: every file has its data (whole or in parts) and its .sha256
            for (k in files) { split(k, f, SUBSEP); if (!(k in sums) || !(k in data)) incomplete[f[1]] = 1 }
            for (id in prefix) print newest[id], id, (id in incomplete) ? "no" : "yes", prefix[id]
        }' | if [ "${ASSETS:-0}" = 1 ]; then cat; else sort -r; fi
}

# keep_tag NAME COMMIT: see keep in the usage above
keep_tag() {
    local name=$1 commit=$2 ref old
    [[ $name =~ ^[A-Za-z0-9][A-Za-z0-9._-]*$ ]] || { echo "Error: keep: '$name' is not an archive name (a letter or digit, then letters, digits, '.', '_' and '-')" >&2; return 1; }
    [[ $commit =~ ^[0-9a-f]{40}$ ]] || { echo "Error: keep $name: '$commit' is not a full commit sha" >&2; return 1; }
    ref=tags/sdk/$name
    old=$(tag_commit "$ref")
    if [ -z "$old" ]; then
        gh api -X POST "repos/{owner}/{repo}/git/refs" -f "ref=refs/$ref" -f "sha=$commit" > /dev/null || true
        # (or another job made it meanwhile)
        old=$(tag_commit "$ref")
    fi
    if [ "$old" = "$commit" ]; then
        echo "the tag sdk/$name is at $commit"
        return 0
    fi
    if [ -n "$old" ]; then
        echo "Error: the tag sdk/$name is at $old, not $commit" >&2
    else
        echo "Error: cannot make the tag sdk/$name at $commit${GH_REPO:+ in $GH_REPO}, which keeps the source of $name reachable: make it by hand from a clone (with an account that may push workflow files), then run this again:" >&2
        printf '  git fetch origin %s && git push origin %s:refs/tags/sdk/%s\n' "$commit" "$commit" "$name" >&2
    fi
    return 1
}

# tag_commit REF: the commit of the tag REF (tags/...), an annotated tag peeled ("" if there is
# no such tag or it can't be read; the sha of what it points to if that is not a commit). On an
# error, gh api prints the error's JSON body on stdout, not the --jq result: it is no answer.
tag_commit() {
    local obj type sha='' i
    obj=$(gh api "repos/{owner}/{repo}/git/ref/$1" --jq '"\(.object.type) \(.object.sha)"' 2> /dev/null) || obj=''
    for i in 1 2 3 4; do
        read -r type sha <<< "$obj"
        [ "$type" = tag ] || break
        obj=$(gh api "repos/{owner}/{repo}/git/tags/$sha" --jq '"\(.object.type) \(.object.sha)"' 2> /dev/null) || obj=''
    done
    [[ ${sha:-} =~ ^[0-9a-f]{40}$ ]] || sha=''
    echo "$sha"
}

if [ "${1:-}" = -R ]; then
    [ $# -ge 2 ] || usage
    export GH_REPO=$2
    shift 2
fi
cmd=${1:-}; shift || true
# (no bash 4 features, and no empty arrays under set -u: macOS' /bin/bash is 3.2)
ere='[^.]+'
case $cmd in
upload)
    title='' notes='' build_name='' name='' suffixes=''
    while getopts t:N:b:a:s: opt; do
        case $opt in
        s) case $OPTARG in ?*=?*) suffixes="$suffixes $OPTARG" ;; *) usage ;; esac ;;
        t) title=$OPTARG ;;
        N) notes=$OPTARG ;;
        b) build_name=$OPTARG ;;
        a) name=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# -ge 2 ] || usage
    # -b and -a go together
    if [ -n "$build_name$name" ] && { [ -z "$build_name" ] || [ -z "$name" ]; }; then usage; fi
    tag=$1; shift
    out=$(mktemp -d "${RUNNER_TEMP:-${TMPDIR:-/tmp}}/sdk_release.XXXXXX")
    trap 'rm -rf "$out"' EXIT
    # Without --target: the tag goes to the head of the default branch. A tag at GITHUB_SHA is
    # refused (HTTP 403 "Resource not accessible by integration") once the default branch has
    # changed a workflow file since that commit, as GITHUB_TOKEN never has the workflows
    # permission (#2370). These releases only hold assets: where their tag points doesn't matter.
    title=${title:-$tag}
    notes=${notes:-Kept $RETENTION_DAYS days; the $KEEP_NEWEST newest of each platform and architecture are always kept.}
    if ! gh release view "$tag" > /dev/null 2>&1 &&
        ! gh release create "$tag" --prerelease --title "$title" --notes "$notes" &&
        ! gh release view "$tag" > /dev/null 2>&1; then # (unless another job created it meanwhile)
        echo "Error: cannot create the release $tag${GH_REPO:+ of $GH_REPO}: create it by hand, then run this again:" >&2
        printf '  gh release create %q --prerelease --title %q --notes %q -R %q\n' "$tag" "$title" "$notes" "${GH_REPO:-OWNER/REPO}" >&2
        exit 1
    fi
    for f in "$@"; do
        asset=$(basename "$f")
        src=$f
        if [ -n "$build_name" ]; then
            case $asset in
            "$build_name"?*)
                suffix=${asset#"$build_name"}
                for r in $suffixes; do [ "$suffix" != "${r%%=*}" ] || suffix=${r#*=}; done
                asset=$name$suffix ;;
            *) echo "Error: $f is not named $build_name<suffix>"; exit 1 ;;
            esac
            src=$out/$asset
            cp "$f" "$src"
        fi
        (cd "$(dirname "$src")" && sha256 "$asset") > "$out/$asset.sha256"
        cat "$out/$asset.sha256"
        if [ "$(wc -c < "$src" | tr -d ' ')" -gt "$PART_BYTES" ]; then
            split -b "$PART_BYTES" -a 2 "$src" "$out/$asset.part"
            [ "$src" = "$f" ] || rm -f "$src"
            files=$(ls "$out/$asset".part??)
        else
            files=$src
        fi
        # the archive first, its .sha256 last (an earlier one set aside first): find then sees
        # only complete archives, and an earlier archive of this name stays until this one is up
        # shellcheck disable=SC2086 # one path per line, without spaces (mktemp, asset names)
        replace_assets "$tag" $files "$out/$asset.sha256"
        # the parts (or the whole file) of an earlier upload of the same name that this one doesn't have
        uploaded=$(for u in $files; do basename "$u"; done)
        assets "$tag" | awk '{print $2}' | while read -r a; do
            case $a in
            "$asset" | "$asset".part??)
                grep -qxF -- "$a" <<< "$uploaded" || { echo "deleting $a (earlier upload)"; delete_asset "$tag" "$a"; } ;;
            esac
        done
        rm -f "$out/$asset".part?? "$out/$asset.sha256"
        [ "$src" = "$f" ] || rm -f "$src"
    done
    ;;
replace)
    [ $# -ge 2 ] || usage
    replace_assets "$@"
    ;;
prune)
    dry=false keep='' unsourced=false delete=false
    while getopts nSxu:d:K:k: opt; do
        case $opt in
        n) dry=true ;;
        S) unsourced=true ;;
        x) delete=true ;;
        u) ere=$OPTARG ;;
        d) RETENTION_DAYS=$OPTARG ;;
        K) KEEP_NEWEST=$OPTARG ;;
        k) keep="$keep $OPTARG" ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# -ge 2 ] || usage
    # (-S: a dry run unless -x; -x only with -S, and never without the pinned archives)
    if [ "$unsourced" = true ]; then
        if [ "$delete" = true ]; then
            [ -n "$keep" ] || { echo "Error: prune -S -x deletes only with the pinned archives as -k ID (none given): nothing deleted" >&2; exit 2; }
        else
            dry=true
        fi
    elif [ "$delete" = true ]; then
        echo "Error: prune -x is for -S (prune without -S deletes unless -n)" >&2; exit 2
    fi
    tag=$1; shift
    list=$(assets "$tag")
    cutoff=$(iso_date $(( ${SDK_RELEASE_NOW:-$(date +%s)} - RETENTION_DAYS * 86400 )))
    # (-S: the IDs that have their <ID>.SOURCES.txt)
    sourced=''
    verb=deleting
    [ "$dry" = false ] || verb="listing (dry run)"
    if [ "$unsourced" = true ]; then
        echo "$tag: $verb the archives without a SOURCES.txt, of: $*"
        sourced=$(ASSETS=1 archives "$ere" "$@" <<< "$list" | awk '$2 == $1 ".SOURCES.txt" { print $1 }' | tr '\n' ' ')
    else
        echo "$tag: $verb the archives uploaded before $cutoff, except the $KEEP_NEWEST newest of each of: $*"
    fi
    # "keep|delete <date> <ID> (<why>)", newest first
    plan=$(archives "$ere" "$@" <<< "$list" | awk -v cutoff="$cutoff" -v n="$KEEP_NEWEST" -v days="$RETENTION_DAYS" -v keep="$keep" \
        -v unsourced="$unsourced" -v sourced="$sourced" '
        BEGIN { split(keep, k, " "); for (i in k) kept[k[i]] = 1; split(sourced, s, " "); for (i in s) has[s[i]] = 1 }
        {
            date = $1; id = $2; complete = $3; prefix = $4
            if (unsourced == "true") why = (id in kept) ? "kept (-k)" : (id in has) ? "has its SOURCES.txt" : ""
            else if (complete == "yes" && count[prefix] < n) { count[prefix]++; why = "one of the " n " newest of " prefix }
            else if (date >= cutoff) why = "less than " days " days old"
            else if (id in kept) why = "kept (-k)"
            else why = ""
            print (why == "" ? "delete" : "keep"), date, id, (why == "" ? "" : "(" why ")")
        }')
    [ -z "$plan" ] || echo "$plan"
    deleted=$(awk '$1 == "delete" {print $3}' <<< "$plan")
    [ -n "$deleted" ] || exit 0
    # the .sha256 first (the reverse of upload): an interrupted prune leaves an incomplete archive
    ASSETS=1 archives "$ere" "$@" <<< "$list" | awk '{print ($2 ~ /\.sha256$/ ? 0 : 1), $0}' | sort -k1,1 -s |
        cut -d' ' -f2- | while read -r id a; do
        grep -qxF -- "$id" <<< "$deleted" || continue
        if [ "$dry" = true ]; then echo "would delete asset $a"; else delete_asset "$tag" "$a"; fi
    done
    ;;
find)
    while getopts u: opt; do
        case $opt in
        u) ere=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# = 2 ] || usage
    tag=$1 prefix=$2
    list=$(assets "$tag" 2> /dev/null) || { echo "no release $tag (or it can't be read)" >&2; exit 0; }
    archives "$ere" "$prefix" <<< "$list" | awk '$3 == "yes" {print $1, $2}'
    ;;
ids)
    while getopts u: opt; do
        case $opt in
        u) ere=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# -ge 1 ] || usage
    sed 's|.*/||; s|^|1970-01-01T00:00:00Z |' | archives "$ere" "$@" | awk '{print $2}'
    ;;
download)
    want=''
    while getopts s: opt; do
        case $opt in
        s) want=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# = 3 ] || usage
    tag=$1 name=$2 dir=$3
    for i in 1 2 3; do
        rm -rf "$dir"; mkdir -p "$dir"
        if gh release download "$tag" -D "$dir" -p "$name.sha256" &&
            { [ -z "$want" ] || [ "$(cut -d' ' -f1 "$dir/$name.sha256")" = "$want" ] ||
                { echo "Error: $name.sha256 on the release $tag is $(cut -d' ' -f1 "$dir/$name.sha256"), not $want" >&2; exit 1; }; } &&
            { gh release download "$tag" -D "$dir" -p "$name" 2> /dev/null ||
                { gh release download "$tag" -D "$dir" -p "$name.part??" &&
                    # joined part by part, to need less disk space
                    for p in "$dir/$name".part??; do cat "$p" >> "$dir/$name"; rm "$p"; done; }; } &&
            (cd "$dir" && sha256 -c "$name.sha256"); then
            ls -l "$dir"
            exit 0
        fi
        echo "download of $name from the release $tag failed or is incomplete (attempt $i)"
        sleep 30
    done
    exit 1
    ;;
key)
    inputs=''
    while getopts i: opt; do
        case $opt in
        i) inputs=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    if [ $# -ge 1 ]; then lines=$(printf '%s\n' "$@"); else lines=$(cat); fi
    lines=$( { grep -v '^$' <<< "$lines" || true; } | LC_ALL=C sort)
    [ -n "$lines" ] || { echo "Error: key needs NAME=VALUE inputs (none given)" >&2; exit 2; }
    while read -r l; do
        case $l in ?*=*) ;; *) echo "Error: $l is not NAME=VALUE" >&2; exit 2 ;; esac
    done <<< "$lines"
    [ -z "$inputs" ] || echo "$lines" > "$inputs"
    sha256 <<< "$lines" | cut -d' ' -f1
    ;;
unchanged)
    while getopts u: opt; do
        case $opt in
        u) ere=$OPTARG ;;
        *) usage ;;
        esac
    done
    shift $((OPTIND - 1))
    [ $# = 3 ] || usage
    tag=$1 prefix=$2 key=$3
    newest=$("$BASH" "$0" find -u "$ere" "$tag" "$prefix" | head -1)
    date=${newest%% *} id=${newest#* }
    old=''
    if [ -z "$id" ]; then
        :
    elif [ -n "${SDK_RELEASE_FILES:-}" ]; then
        old=$(head -1 "$SDK_RELEASE_FILES/$id-build-key.txt" 2> /dev/null || true)
    else
        old=$(gh release download "$tag" -p "$id-build-key.txt" -O - 2> /dev/null | head -1 || true)
    fi
    if [ -n "$old" ] && [ "$old" = "$key" ]; then
        echo "unchanged since $date ($key): $id on $tag"
        exit 0
    fi
    echo "$prefix on $tag: key ${old:-none}${id:+ (${id#"$prefix"})}, now $key"
    exit 1
    ;;
keep)
    [ $# = 2 ] || usage
    keep_tag "$1" "$2"
    ;;
keep-all)
    [ $# -ge 1 ] || usage
    failed=0
    for tag in "$@"; do
        list=$(assets "$tag") || { echo "Error: cannot read the assets of the release $tag" >&2; failed=1; continue; }
        # (on fd 3: gh reads stdin)
        while read -r a <&3; do
            name=${a%.SOURCES.txt}
            if [ -n "${SDK_RELEASE_FILES:-}" ]; then
                first=$(head -1 "$SDK_RELEASE_FILES/$a" 2> /dev/null || true)
            else
                first=$(gh release download "$tag" -p "$a" -O - 2> /dev/null | head -1 || true)
            fi
            commit=$(sed -n -E 's/.*, commit ([0-9a-f]{40}):$/\1/p' <<< "$first")
            if [ -z "$commit" ]; then
                echo "Error: $tag: $a names no commit on its first line (\"..., commit <sha>:\"): ${first:-unreadable}" >&2
                failed=1
            elif ! keep_tag "$name" "$commit"; then
                failed=1
            fi
        done 3< <(awk '$2 ~ /\.SOURCES\.txt$/ { print $2 }' <<< "$list")
    done
    exit "$failed"
    ;;
*)
    usage ;;
esac
