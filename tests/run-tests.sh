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
   if (cd "$scratch" && "$program" "$input") \
       > "$scratch/error.out" 2> "$scratch/error.err"; then
      printf '%s should be rejected\n' "${input##*/}" >&2
      exit 1
   fi
   # Optional .err files specify diagnostic fragments for checker failures.
   # A runtime failure or syntax error must not satisfy these regressions.
   if [[ -f ${input%.sash}.err ]]; then
      diagnostic=$(< "$scratch/error.err")
      while IFS= read -r expected || [[ -n $expected ]]; do
         if [[ $diagnostic != *"$expected"* ]]; then
            printf '%s: missing diagnostic: %s\n' "${input##*/}" "$expected" >&2
            cat "$scratch/error.err" >&2
            exit 1
         fi
      done < "${input%.sash}.err"
      if [[ -s $scratch/error.out ]]; then
         printf '%s produced output before checker rejection\n' "${input##*/}" >&2
         exit 1
      fi
   fi
   printf '%s rejected as expected\n' "${input##*/}"
done
