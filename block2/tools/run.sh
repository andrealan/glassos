#!/usr/bin/env bash
# Runs GlassOS with the commands of a demo file and draws the Gantt chart.
#   tools/run.sh demos/fifo-sjf.txt
# Produces out/<name>.log (the full output) and out/<name>.html.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ $# -ne 1 ] || [ ! -f "$1" ]; then
  echo "usage: tools/run.sh demos/<demo>.txt" >&2
  exit 1
fi

make -s
name=$(basename "$1" .txt)
mkdir -p out
log="out/$name.log"

# Stop QEMU after 5 minutes if a demo hangs. macOS has no "timeout" command
# (Homebrew's coreutils installs it as "gtimeout"): without either, run without a limit.
limit=""
if command -v timeout >/dev/null 2>&1; then
  limit="timeout 300"
elif command -v gtimeout >/dev/null 2>&1; then
  limit="gtimeout 300"
fi

# The initial blank line absorbs the first character, which the firmware may
# swallow during boot. "halt" at the end powers QEMU off.
{ echo; cat "$1"; echo; echo halt; } |
  $limit "${QEMU:-qemu-system-riscv64}" -machine virt -bios default -m 128M -smp 1 \
    -nographic -kernel build/kernel.elf | tr -d '\r' > "$log" || true

# Show the output without the trace lines
grep -av '^@ ' "$log" | sed -n '/^GlassOS/,$p'
echo
if grep -aq '^@ ' "$log"; then
  python3 tools/gantt.py "$log" --html "out/$name.html"
fi
# Block 2: page replacement, if the demo used swap with the trace on
if grep -aq '^@ .* REF ' "$log"; then
  python3 tools/paging.py "$log"
fi
