#!/usr/bin/env bash
# Esegue GlassOS con i comandi di un file di demo e disegna il Gantt.
#   tools/run.sh demos/fifo-sjf.txt
# Produce out/<nome>.log (tutto l'output) e out/<nome>.html.
set -euo pipefail
cd "$(dirname "$0")/.."

if [ $# -ne 1 ] || [ ! -f "$1" ]; then
  echo "uso: tools/run.sh demos/<demo>.txt" >&2
  exit 1
fi

make -s
name=$(basename "$1" .txt)
mkdir -p out
log="out/$name.log"

# La riga vuota iniziale assorbe il primo carattere, che il firmware può
# consumare durante il boot. "halt" alla fine spegne QEMU.
{ echo; cat "$1"; echo; echo halt; } |
  timeout 300 "${QEMU:-qemu-system-riscv64}" -machine virt -bios default -m 128M -smp 1 \
    -nographic -kernel build/kernel.elf | tr -d '\r' > "$log" || true

# Mostra l'output senza le righe di traccia
grep -av '^@ ' "$log" | sed -n '/^GlassOS/,$p'
echo
if grep -aq '^@ ' "$log"; then
  python3 tools/gantt.py "$log" --html "out/$name.html"
fi
