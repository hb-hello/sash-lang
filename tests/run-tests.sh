#!/usr/bin/env bash
set -euo pipefail

program=$(realpath "${1:-./sashcheck}")
test_dir=$(realpath "${2:-tests}")
scratch=$(mktemp -d)
trap 'rm -rf -- "$scratch"' EXIT

for input in "$test_dir"/*.sash; do
   name=${input##*/}
   name=${name%.sash}
   # interactive*.sash may recover from errors, so they run only with -i.
   [[ $name == interactive* ]] && continue
   mkdir "$scratch/$name"
   if ! (cd "$scratch/$name" && "$program" "$input") \
       > "$scratch/$name.out" 2> "$scratch/$name.err"; then
      printf '%s failed\n' "$name" >&2
      sed -n '1,20p' "$scratch/$name.err" >&2
      exit 1
   fi
   if [[ -f "$test_dir/$name.out" ]]; then
      diff -u "$test_dir/$name.out" "$scratch/$name.out"
   fi
   printf '%s passed\n' "$name"
done

for input in "$test_dir/definitions.sash" "$test_dir"/interactive*.sash; do
   name=${input##*/}
   name=${name%.sash}
   if ! "$program" -i < "$test_dir/$name.sash" \
       > "$scratch/$name.interactive.out" \
       2> "$scratch/$name.interactive.err"; then
      printf '%s failed in interactive mode\n' "$name" >&2
      sed -n '1,20p' "$scratch/$name.interactive.err" >&2
      exit 1
   fi
   diff -u "$test_dir/$name.out" \
           "$scratch/$name.interactive.out"
   printf '%s passed in interactive mode\n' "$name"
done

for input in "$test_dir"/errors/*.sash; do
   if (cd "$scratch" && "$program" "$input") >/dev/null 2>&1; then
      printf '%s should be rejected\n' "${input##*/}" >&2
      exit 1
   fi
   printf '%s rejected as expected\n' "${input##*/}"
done
