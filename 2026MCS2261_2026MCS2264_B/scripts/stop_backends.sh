#!/bin/bash

ROOT="$(cd "$(dirname "$0")/.." && pwd)"

for i in 1 2 3 4; do
    pid_file="$ROOT/logs/backend${i}.pid"

    if [ -f "$pid_file" ]; then
        pid=$(cat "$pid_file")
        if kill -0 "$pid" 2>/dev/null; then
            echo "Stopping backend $i (PID $pid)"
            kill "$pid" 2>/dev/null || true
        fi
        rm -f "$pid_file"
    fi
done
