#!/usr/bin/env bash
#
# Checks .github/cross-compilation-matrix.yaml and prints what
# .github/workflows/cross-compilation.yml needs from it:
#
#   targets=<JSON list>          one job per target
#   configurations=<JSON list>   every option combination, in build order
#   timeout-minutes=<number>     the time limit for each target job
#
# In GitHub Actions the lines go to $GITHUB_OUTPUT. Run it locally from the
# repository root after editing the matrix file to check it and see the
# combinations. It needs bash, yq v4 and jq.
#
# Usage: scripts/load-cross-compilation-matrix.sh [matrix-file]
#
# If the file has a problem, it prints one ::error:: line per problem and
# exits 1, before any build starts.

set -euo pipefail

MATRIX_FILE="${1:-.github/cross-compilation-matrix.yaml}"
CMAKE_LISTS="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)/CMakeLists.txt"
OUTPUT="${GITHUB_OUTPUT:-/dev/stdout}"

# Time limit per combination. The slowest combination took about 4.5 minutes in CI.
MINUTES_PER_COMBINATION=5
# Time for the checkout and the package installs.
SETUP_MINUTES=5

fail() {
    while IFS= read -r problem; do
        echo "::error file=${MATRIX_FILE}::${problem}"
    done <<< "$1"
    exit 1
}

command -v yq > /dev/null || fail "yq v4 is not installed"
command -v jq > /dev/null || fail "jq is not installed"

# Options that CMakeLists.txt passes to dependency builds, as the variable
# names in its set(BUILD_ARGS ...), list(APPEND BUILD_ARGS ...) and
# build_dependency(...) blocks. A library option must not set them, because
# library-options combinations reuse the dependencies.
DEPENDENCY_BUILD_OPTIONS=$(awk '
    # CMake commands are case-insensitive and allow spaces before the parenthesis.
    tolower($0) ~ /set[ \t]*\([ \t]*build_args|list[ \t]*\([ \t]*append[ \t]+build_args|build_dependency[ \t]*\(/ { inblock = 1; depth = 0 }
    inblock {
        print
        s = $0; opens = gsub(/\(/, "", s); s = $0; closes = gsub(/\)/, "", s)
        depth += opens - closes
        if (depth <= 0) inblock = 0
    }' "$CMAKE_LISTS" | { grep -oE -- '-D[A-Za-z0-9_]+=\$\{[A-Za-z0-9_]+\}' || true; } |
    sed -E 's/.*\$\{([A-Za-z0-9_]+)\}/\1/' | sort -u | jq -R -s -c 'split("\n") | map(select(length > 0))')
[[ "$DEPENDENCY_BUILD_OPTIONS" != "[]" ]] ||
    fail "found no options passed to dependency builds in ${CMAKE_LISTS}; update this script to match it"

# yq prints one JSON value per YAML document. Collect them, so a file with more
# than one document is caught below instead of only its last one being used.
DOCUMENTS=$(yq -o=json -I=0 '.' "$MATRIX_FILE" | jq -c -s '.') || fail "cannot read ${MATRIX_FILE} as YAML"

# yq keeps a key that is written twice in a mapping, and jq then keeps only its
# last value. So a copied list or line whose key was not renamed would be dropped.
# yq also lets a merge key (<<) override the keys written before it, against
# the YAML spec, so a value written in the file would not be the one used.
REPEATED_KEYS=$(yq -o=json -I=0 '[.. | select(tag == "!!map") | {"path": path, "keys": keys}]' "$MATRIX_FILE" |
    jq -r -s '.[][] | (.path | map(tostring) | join(".") | if . == "" then "the file" else . end) as $where
        | (.keys | group_by(.)[] | select(length > 1) | "\($where): the key \(.[0]) is written more than once"),
          (select(.keys | index("<<") > 0) | "\($where): write the merge key (<<) first; yq lets it override the keys before it")')
[[ -z "$REPEATED_KEYS" ]] || fail "$REPEATED_KEYS"

# Every problem in the file, one per line. Empty when the file is valid.
PROBLEMS=$(jq -r --argjson dependency_build_options "$DEPENDENCY_BUILD_OPTIONS" '
    def is_text: type == "string" and test("\\S") and (test("\n") | not);
    # cmake also takes "-D NAME=VALUE", with a space.
    def option_names: [scan("-D\\s*([A-Za-z0-9_]+)") | .[0]];

    # $where is the list, $required the keys every entry needs, $text_keys the
    # keys that must be non-empty single-line strings. Other required keys must
    # be strings (cmake_flags can be empty).
    def check_list($where; $required; $text_keys):
        if type != "array" or length == 0 then
            "\($where) must be a non-empty list"
        else
            (to_entries[] | .key as $i | .value as $entry
                | if ($entry | type) != "object" then
                    "\($where)[\($i)] must be a mapping"
                  else
                    ($entry | keys[] | select(IN($required[]) | not)
                        | "\($where)[\($i)]: unknown key \(.)"),
                    ($required[] as $key | $entry[$key] as $value
                        | if $value == null then
                            "\($where)[\($i)]: missing \($key)"
                          elif IN($text_keys[]; $key) then
                            ($value | select(is_text | not) | "\($where)[\($i)].\($key) must be a non-blank string on one line")
                          elif ($value | type) != "string" then
                            "\($where)[\($i)].\($key) must be a string"
                          elif ($value | test("[\"\u0027\\\\]")) then
                            "\($where)[\($i)].\($key): the flags are split on spaces, and cmake gets quotes and backslashes as part of a value, so leave them out"
                          else empty end)
                  end),
            ([.[] | objects | .name | strings] | group_by(.) | map(select(length > 1))[]
                | "\($where): the name \"\(.[0])\" is used more than once")
        end;

    # $where is the group. Each key is an option list of {name, cmake_flags} values.
    def check_group($where; $allow_empty):
        if type != "object" or (length == 0 and ($allow_empty | not)) then
            "\($where) must be a mapping of option lists"
        else
            to_entries[] | .key as $list | .value
            | check_list("\($where).\($list)"; ["name", "cmake_flags"]; ["name"]),
              (arrays | [.[] | objects | select(.cmake_flags | type == "string")
                  | {name, flags: ([.cmake_flags | gsub("-D\\s+"; "-D") | scan("\\S+")] | sort)}]
                | group_by(.flags) | map(select(length > 1))[]
                | "\($where).\($list): \(map("\"\(.name)\"") | join(" and ")) have the same cmake_flags")
        end;

    if length != 1 then
        "the file must hold exactly one YAML document"
    elif (.[0] | type) != "object" then
        "the file must be a mapping"
    else
        .[0]
        | (keys[] | select(IN("targets", "dependency-options", "library-options") | not)
            | "unknown top-level key \(.)"),
          (.targets | check_list("targets";
              ["name", "runner", "install", "cc", "cxx", "cmake_flags", "file-expected-output"];
              ["name", "runner", "install", "cc", "cxx", "file-expected-output"])),
          (."dependency-options" | check_group("dependency-options"; false)),
          (."library-options" | check_group("library-options"; true)),
          ([(."dependency-options" | objects | keys[]), (."library-options" | objects | keys[])]
              | group_by(.) | map(select(length > 1))[]
              | "the option list \(.[0]) is in both dependency-options and library-options"),
          # Each -D option is set in one place only: in the targets, or in one option
          # list. Otherwise the last flag on the cmake line wins, and a job builds
          # something other than its name says.
          ([(.targets | arrays | .[] | objects | .cmake_flags | strings | option_names[]
                | {owner: "targets", option: .}),
            (("dependency-options", "library-options") as $group | .[$group] | objects
                | to_entries[] | .key as $list | .value | arrays | .[] | objects
                | .cmake_flags | strings | option_names[] | {owner: "\($group).\($list)", option: .})]
           | unique | group_by(.option) | map(select(length > 1))[]
           | "-D\(.[0].option) is set in \(map(.owner) | join(" and ")); set each option in one place only"),
          # A library option must not set an option that the dependency builds read.
          (."library-options" | objects | to_entries[] | .key as $list | .value | arrays | .[] | objects
           | .name as $name | .cmake_flags | strings | option_names[]
           | select(IN($dependency_build_options[]))
           | "library-options.\($list) \"\($name)\": CMakeLists.txt passes \(.) to a dependency build, so it belongs in dependency-options")
    end' <<< "$DOCUMENTS")
[[ -z "$PROBLEMS" ]] || fail "$PROBLEMS"

MATRIX=$(jq -c '.[0]' <<< "$DOCUMENTS")

# Collapses whitespace, so a value written over several YAML lines reaches the
# shell as one line.
ONE_LINE='def one_line: gsub("\\s+"; " ") | ltrimstr(" ") | rtrimstr(" ");'

TARGETS=$(jq -c "${ONE_LINE}"'.targets | map(.install |= one_line | .cmake_flags |= one_line)' <<< "$MATRIX")

# One value from each option list, the first list varying slowest. The
# dependency-options lists come first, so the combinations that share their
# dependencies are next to each other. "deps" holds those dependencies' flags:
# the build step rebuilds the dependencies whenever it changes.
CONFIGURATIONS=$(jq -c "${ONE_LINE}"'
    [."dependency-options"[]] as $dependency_lists
    | [($dependency_lists + [(."library-options" // {})[]]) | combinations
        | {name: (map(.name) | join(", ")),
           deps: (.[0:($dependency_lists | length)] | map(.cmake_flags) | join(" ") | one_line),
           cmake_flags: (map(.cmake_flags) | join(" ") | one_line)}]' <<< "$MATRIX")

COMBINATIONS=$(jq 'length' <<< "$CONFIGURATIONS")
TIMEOUT_MINUTES=$((SETUP_MINUTES + MINUTES_PER_COMBINATION * COMBINATIONS))

{
    echo "targets=${TARGETS}"
    echo "configurations=${CONFIGURATIONS}"
    echo "timeout-minutes=${TIMEOUT_MINUTES}"
} >> "$OUTPUT"
