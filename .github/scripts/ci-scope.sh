#!/usr/bin/env bash
# How much a build run checks (user, 30 November 2026). A push that changes one or more plugins
# measures CPU only for those plugins, runs the Mac's pluginval only on their bundles, and skips
# the Intel (Rosetta) test pass; the website's demo clips render only when the UI changed. Every
# other run is full: a manual run, a release (CMakeLists.txt's project VERSION changes), a push
# whose commit message says [full ci], a push that changes no plugin (fancy-core, tools, cmake,
# the workflow), and a new branch. The DSP, legacy and host tests always run in full.
#
# In: EVENT (github.event_name), BEFORE and AFTER (the push's range). Out, to GITHUB_OUTPUT or
# stdout: full, plugins (space-separated folder names under plugins/), measure (a regular
# expression for the measurement tests' names, case-insensitive), demos.
set -euo pipefail

all="kicker exciter comp eq verb delay multicomp fir gate limit ds dsmini sature room ts chorus harmony"

# Longest first, so a test file's name finds dsmini before ds and multicomp before comp.
by_length=$(printf '%s\n' $all | awk '{ print length, $0 }' | sort -rn | cut -d' ' -f2)

full=false
reason=""
files=""

if [ "${EVENT:-}" != "push" ]; then
    full=true; reason="not a push (${EVENT:-unknown})"
elif [ -z "${BEFORE:-}" ] || [ "$BEFORE" = "0000000000000000000000000000000000000000" ] || ! git cat-file -e "$BEFORE^{commit}" 2>/dev/null; then
    full=true; reason="no earlier commit to compare with"
else
    files=$(git diff --name-only "$BEFORE" "$AFTER")

    if git log --format=%B "$BEFORE..$AFTER" | grep -qi '\[full ci\]'; then
        full=true; reason="[full ci] in a commit message"
    elif git diff "$BEFORE" "$AFTER" -- CMakeLists.txt | grep -qE '^[+-]project\(.*VERSION'; then
        full=true; reason="the release version changed"
    fi
fi

plugins=""

add() {
    case " $plugins " in *" $1 "*) ;; *) plugins="${plugins:+$plugins }$1" ;; esac
}

while IFS= read -r file; do
    [ -n "$file" ] || continue

    case "$file" in
        plugins/*/*)
            add "$(echo "$file" | cut -d/ -f2)"
            ;;
        tests/*)
            # A plugin's test file starts with its name, then a capital or a non-letter
            # (DsMiniTests, KickerRound2Tests, LegacyEqV175Dsp.h); DspRevisionTests and
            # ComplexFftTests are shared, not DS's or Comp's.
            name=$(basename "$file" | sed 's/^Legacy//')
            lower=$(echo "$name" | tr '[:upper:]' '[:lower:]')
            for plugin in $by_length; do
                next="${name:${#plugin}:1}"
                if [ "${lower:0:${#plugin}}" = "$plugin" ] && ! [[ "$next" =~ [a-z] ]]; then
                    add "$plugin"; break
                fi
            done
            ;;
    esac
done <<< "$files"

# DS and DS-Mini run one engine, and each one's tests check the other.
case " $plugins " in *" ds "*|*" dsmini "*) add ds; add dsmini ;; esac

if [ "$full" = false ] && [ -z "$plugins" ]; then
    full=true; reason="no plugin's own files changed"
fi

if [ "$full" = true ]; then
    plugins="$all"
    measure="."
    demos=true
else
    reason="changed: $plugins"
    measure=""

    for plugin in $plugins; do
        case "$plugin" in
            eq) names="eq|dynamic eq|bench: fancy eq" ;;
            multicomp) names="multicomp|upward" ;;
            fir) names="fir|adaptive" ;;
            *) names="$plugin" ;;
        esac
        measure="${measure:+$measure|}$names"
    done

    measure="^($measure)( |$)"

    # The demo clips show the editors: render them when anything drawn may have changed.
    if echo "$files" | grep -qE 'Editor|fancy-core/include/fancy/ui/|fancy-core/src/(Analyzer|Controls|Meter|Popups|PresetBrowser|ShellEditor|Style|WorkflowControls|LevelHistory|DeEsserHistory)\.cpp|tools/screens/'; then
        demos=true
    else
        demos=false
    fi
fi

{
    echo "full=$full"
    echo "plugins=$plugins"
    echo "measure=$measure"
    echo "demos=$demos"
} | tee -a "${GITHUB_OUTPUT:-/dev/null}"

echo "Scope: $( [ "$full" = true ] && echo full || echo filtered ) ($reason)"
