#!/bin/bash
# Applies the patches this device carries for projects we do not fork (patches/<project path>/*.patch,
# in name order, with git am so the original author stays). Run from the top of the tree after every
# `repo sync`: a patch already in a project is skipped.
#   device/pc/pc_x86_64/patches/apply.sh [--waydroid]
# With --waydroid, patches/waydroid/<project path>/*.patch are also applied.
set -euo pipefail
TOP=$(cd "$(dirname "$0")/../../../.." && pwd)
HERE=$(cd "$(dirname "$0")" && pwd)
APPLY_WAYDROID=0
if [ "${1:-}" = "--waydroid" ]; then
	APPLY_WAYDROID=1
fi

apply_tree() {
	local root=$1
	cd "$root"
	find . -name '*.patch' -printf '%h\n' | sort -u | while read -r dir; do
		project=${dir#./}
		case "$project" in
			waydroid|waydroid/*) continue ;;
		esac
		for patch in "$root/$project"/*.patch; do
			[ -e "$patch" ] || continue
			# The Subject header of a long title goes on in indented lines; they are one subject.
			subject=$(awk '/^Subject: /{s=$0; sub(/^Subject: (\[PATCH[^]]*\] )?/, "", s)
				while ((getline line) > 0 && line ~ /^[ \t]/) { sub(/^[ \t]+/, " ", line); s = s line }
				print s; exit}' "$patch")
			# grep without -q reads all of git log: -q would stop early, git log would die of SIGPIPE and pipefail
			# would turn a patch already applied into one to apply again.
			if git -C "$TOP/$project" log --format=%s -200 | grep -xF -- "$subject" >/dev/null; then
				echo "$project: already has \"$subject\""
				continue
			fi
			git -C "$TOP/$project" am -q --3way "$patch"
			echo "$project: applied \"$subject\""
		done
	done
}

apply_tree "$HERE"
if [ "$APPLY_WAYDROID" -eq 1 ] && [ -d "$HERE/waydroid" ]; then
	apply_tree "$HERE/waydroid"
fi
