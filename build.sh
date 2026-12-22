#!/usr/bin/env bash
set -euo pipefail

root=$(cd -- "$(dirname -- "${BASH_SOURCE[0]}")" && pwd)
cd "$root"
python=${PYTHON:-python3}
read -r version < VERSION
revision=${RADIO_BUILD_REVISION:-$(git rev-parse --short=8 HEAD 2>/dev/null || printf LOCAL)}
[[ $revision =~ ^([0-9a-f]{8,40}|LOCAL)$ ]]
printf '#define RADIO_TO_DRONE_VERSION "%s"\n#define RADIO_TO_DRONE_REVISION "%s"\n' \
    "${version^^}" "${revision:0:12}" > app/radio_build_version.h

case "${1:-host}" in
  host)
    "$python" base/tools/build.py app --host
    mkdir -p build
    out=$(mktemp -d "$root/build/test-XXXXXX")
    if [[ -z ${APOREE_TEST_STREAM:-} ]]; then
      APOREE_TEST_STREAM="$out/reference.mp3"
      ffmpeg -hide_banner -loglevel error -f lavfi -i sine=frequency=440:sample_rate=44100 \
        -t 90 -c:a libmp3lame -b:a 128k "$APOREE_TEST_STREAM"
    fi
    APOREE_TEST_STREAM=$(realpath "$APOREE_TEST_STREAM")
    export APOREE_TEST_STREAM
    "$python" tools/live_catalog.py build "$out/live-catalog.bin"
    cd "$out"
    for scenario in "$root"/tests/radio/*.host; do
      printf '== %s ==\n' "${scenario##*/}"
      if [[ $scenario == */radio-ram-takes.host ]]; then
        FM1_TEST_RAM_TAKES=1 "$root/app/build/host/radio_host" "$scenario" "$out"
      elif [[ $scenario == */radio-wifi-empty.host ]]; then
        FM1_TEST_NO_NETWORKS=1 "$root/app/build/host/radio_host" "$scenario" "$out"
      else
        "$root/app/build/host/radio_host" "$scenario" "$out"
      fi
    done
    printf 'Test results in %s\n' "$out"
    ;;
  device)
    mkdir -p build
    "$python" tools/live_catalog.py build build/live-catalog.bin
    "$python" base/tools/build.py app --release "$version" --world-catalog build/live-catalog.bin
    sha256sum "app/build/radio-$version.fwsc"
    ;;
  *)
    printf 'Usage: %s [host|device]\n' "$0" >&2
    exit 2
    ;;
esac
