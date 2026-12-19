#!/bin/bash
set -e

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
SERVER="$ROOT/partA/server"

if [ ! -x "$SERVER" ]; then
    echo "error: Part A server binary not found at $SERVER" >&2
    exit 1
fi

mkdir -p "$ROOT/logs"
rm -f "$ROOT/logs"/backend*_metrics.csv "$ROOT/logs"/backend*.pid

for i in 1 2 3 4; do
    echo "Starting backend $i..."
    "$SERVER" \
        --sched rr \
        --quantum 8192 \
        --file "$ROOT/backend_data/backend$i" \
        --config "$ROOT/configs/backend$i.json" \
        --metrics-out "$ROOT/logs/backend${i}_metrics.csv" &
    echo $! > "$ROOT/logs/backend${i}.pid"
done

echo "All four backends started."
echo "Ports: 9001 9002 9003 9004"
