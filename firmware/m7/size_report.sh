#!/bin/bash
# size_report.sh: compares firmware sizes between two builds, and checks flash use
# against a limit.
#
# usage: size_report.sh <base dir> <new dir> <flash limit in bytes>
#   <base dir>  folder of .elf files built from the base commit (may be missing or empty)
#   <new dir>   folder of .elf files built from this commit
#
# Flash = text + data (code, constants, and the starting values of globals)
# RAM   = data + bss  (globals only: the heap and stack come on top)
#
# Exits with 1 if any image in <new dir> uses more flash than the limit.

base_dir="$1"
new_dir="$2"
flash_limit="$3"

if [ $# -ne 3 ]; then
	echo "usage: size_report.sh <base dir> <new dir> <flash limit in bytes>" >&2
	exit 2
fi

# Prints "<flash> <ram>" for one .elf file. arm-none-eabi-size prints a header
# line, then "text data bss dec hex filename"; awk adds up the columns we want.
sizes_of() {
	arm-none-eabi-size "$1" | awk 'NR == 2 { print $1 + $2, $2 + $3 }'
}

status=0
format="%-20s %10s %10s %8s   %10s %10s %8s\n"

printf "$format" "image" "flash was" "flash now" "change" "RAM was" "RAM now" "change"

for elf in "$new_dir"/*.elf; do

	name=$(basename "$elf" .elf)
	read -r flash ram < <(sizes_of "$elf")

	if [ -f "$base_dir/$name.elf" ]; then
		read -r base_flash base_ram < <(sizes_of "$base_dir/$name.elf")
		printf "$format" "$name" "$base_flash" "$flash" "$(printf '%+d' $((flash - base_flash)))" \
		                         "$base_ram"   "$ram"   "$(printf '%+d' $((ram - base_ram)))"
	else
		printf "$format" "$name" "-" "$flash" "new" "-" "$ram" "new"
	fi

	if [ "$flash" -gt "$flash_limit" ]; then
		echo "  ERROR: $name uses $flash bytes of flash, over the limit of $flash_limit" >&2
		status=1
	fi
done

exit $status
