#!/usr/bin/env bash
# Paired source-archive comparison; does not touch the working tree.
set -euo pipefail

if [[ $# -lt 2 || $# -gt 4 ]]; then
    echo "Usage: bash tools/benchmark_session_build.sh BASE CANDIDATE [JOBS=4] [TRIALS=2]" >&2
    exit 2
fi
root=$(git rev-parse --show-toplevel)
base=$(git -C "$root" rev-parse --verify "$1^{commit}")
candidate=$(git -C "$root" rev-parse --verify "$2^{commit}")
jobs=${3:-4}
trials=${4:-2}
[[ "$jobs" =~ ^[1-9][0-9]*$ && "$trials" =~ ^[1-9][0-9]*$ ]] || exit 2
work=$(mktemp -d "${TMPDIR:-/tmp}/grafite-s5.XXXXXXXX")
trap 'rm -rf "$work"' EXIT

printf 'GRAFITE S5a paired benchmark\nBase: %s\nCandidate: %s\nJobs: %s\nTrials: %s\n' \
    "$base" "$candidate" "$jobs" "$trials"
uname -a
if [[ $(uname -s) == Darwin ]]; then
    sysctl -n hw.model hw.logicalcpu hw.memsize
fi
"${CXX:-c++}" --version
cmake --version
# Deliberately disable compiler launchers/cache for matched builds.
export CCACHE_DISABLE=1 SCCACHE_DISABLE=1

measure() {
    local label=$1
    shift
    printf '\n=== %s ===\n' "$label"
    /usr/bin/time -p "$@"
}

run_trial() {
    local label=$1 ref=$2 trial=$3
    local source="$work/$trial-$label/source"
    local build="$work/$trial-$label/build"
    mkdir -p "$source"
    git -C "$root" archive "$ref" | tar -xf - -C "$source"
    printf '\n--- trial %s / %s / %s ---\n' "$trial" "$label" "$ref"
    cmake -S "$source" -B "$build" -G 'Unix Makefiles' \
        -DCMAKE_BUILD_TYPE=Release -DGRAFITE_BUILD_TOOLS=ON \
        -DCMAKE_CXX_COMPILER_LAUNCHER= -DGRAFITE_INSTALL=ON
    measure "B1 clean" cmake --build "$build" --parallel "$jobs"
    measure "B2 no-op" cmake --build "$build" --parallel "$jobs"
    touch "$source/include/grafite/session/session_json.hpp"
    measure "B3 touch public session_json.hpp" cmake --build "$build" --parallel "$jobs"
    touch "$source/include/grafite/session/session_definition.hpp"
    measure "B4 touch session_definition.hpp" cmake --build "$build" --parallel "$jobs"
    if [[ -f "$source/src/session/json.hpp" ]]; then
        touch "$source/src/session/json.hpp"
    else
        touch "$source/include/grafite/session/detail/json.hpp"
    fi
    measure "B5 touch private JSON implementation" cmake --build "$build" --parallel "$jobs"
    printf '\n--- binary sizes (bytes) ---\n'
    for name in grafited grafite_synth grafite_session_migrate \
        test_session_definition test_session_serialization test_session_preset \
        test_module_catalog test_schema_migration libgrafite_session.a; do
        if [[ -f "$build/$name" ]]; then
            printf '%s %s\n' "$name" "$(wc -c < "$build/$name" | tr -d '[:space:]')"
        fi
    done
    measure "full CTest" ctest --test-dir "$build" --output-on-failure
    # The independent consumer project is relocated by installed_consumer.
    # Measure only its identical main.cpp target, not the extra S5a core test.
    local consumer="$build/package-tests/installed/build"
    if [[ ! -d "$consumer" ]]; then
        echo "Missing installed consumer build: $consumer" >&2
        return 1
    fi
    measure "B6 installed consumer clean build" \
        cmake --build "$consumer" --target consumer --clean-first --parallel "$jobs"
    printf 'consumer %s\n' "$(wc -c < "$consumer/consumer" | tr -d '[:space:]')"
    rm -rf "$work/$trial-$label"
}

for ((trial=1; trial<=trials; trial++)); do
    if (( trial % 2 == 1 )); then
        run_trial base "$base" "$trial"
        run_trial candidate "$candidate" "$trial"
    else
        run_trial candidate "$candidate" "$trial"
        run_trial base "$base" "$trial"
    fi
done
printf '\nALL BENCHMARK CHECKS PASSED\n'
