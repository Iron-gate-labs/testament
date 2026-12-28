#!/bin/bash
# Build one Testament variant from this source tree and assemble its portable release archive.
#
#   tools/build-release.sh enabled|disabled OUTPUT_DIR [assemble-release.py options]
#
# Run tools/content/build-content.py first. Uses no network. JOBS sets the number of compile jobs.
set -euo pipefail
variant=${1:?enabled or disabled}
output=${2:?output directory}
shift 2
case "$variant" in enabled) browser=ON ;; disabled) browser=OFF ;; *) echo "unknown variant" >&2; exit 2 ;; esac
source=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")/.." && pwd)
version=$(sed -n 's/^set(TESTAMENT_RELEASE_VERSION "\(.*\)")$/\1/p' "$source/CMakeLists.txt")
mkdir -p -- "$output"
output=$(cd -- "$output" && pwd)
build="$output/build-$variant"
stage="$output/stage-$variant"
[ ! -e "$stage" ] || { echo "Remove $stage first." >&2; exit 2; }
cmake -S "$source" -B "$build" -G Ninja -DCMAKE_BUILD_TYPE=Release -DTESTAMENT_BROWSER="$browser"
cmake --build "$build" --parallel "${JOBS:-$(nproc)}"
cmake --install "$build" --prefix "$stage"
QT_QPA_PLATFORM=offscreen python3 "$source/tools/assemble-release.py" \
    --approvals "$source/packaging/resource-approvals.json" --variant "$variant" --version "$version" \
    --stage "$stage" --source "$source" --collections "$source/data/release" --tests "$build" \
    --josephus "$source/data/release/josephus" --output "$output" "$@"
