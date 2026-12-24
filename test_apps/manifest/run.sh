#!/bin/sh
# Build and run the host tests. Needs IDF_PATH, for its copy of cJSON.
set -eu
cd "$(dirname "$0")"
cjson="${IDF_PATH:?}/components/json/cJSON"
out="$(mktemp)"
trap 'rm -f "$out"' EXIT
cc -Wall -Wextra -Werror -fsanitize=address,undefined \
    -I../../main -I"$cjson" test_manifest.c \
    ../../main/update_manifest.c "$cjson/cJSON.c" -o "$out"
"$out"
