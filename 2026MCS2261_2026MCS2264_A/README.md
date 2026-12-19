# COL7524 Advanced Computer Networks — Assignment 2 Part A
## Link Scheduling

**Students:** Harsh Vekariya (2026MCS2261), Jeet Singh (2026MCS2264)

## 1. Build

```bash
make clean
make
```

The build produces `server` and `client` and uses only C++17, POSIX sockets and pthreads. The JSON parser is vendored under `src/common/simple_json.hpp`.

## 2. Run the server

```bash
./server --sched fcfs --config config.json --file data/server_storage --metrics-out metrics.csv
./server --sched sjf  --config config.json --file data/server_storage --metrics-out metrics.csv
./server --sched rr   --quantum 8192 --config config.json --file data/server_storage --metrics-out metrics.csv
./server --sched drr  --quantum 8192 --config config.json --file data/server_storage --metrics-out metrics.csv
```

`--sched` is required. `--quantum` is required only for RR/DRR. `--file` is the server storage directory. The reference experiments use **Q = 8192 bytes**.

On SIGINT/SIGTERM the server stops accepting new connections, joins admission threads, drains all already-admitted scheduler requests, joins workers, and then exits after the metrics CSV has been finalized. The listening socket uses `SO_REUSEADDR`.

## 3. Client

```bash
./client --config config.json load workload --requests 2000
```

`workload/` is the immutable experiment source directory. The server storage directory is separate so GET downloads and PUT updates cannot alter the workload directory used to select subsequent requests.

`load` first seeds the server with every workload file once; those first seed PUTs are excluded from the experiment CSV. The measured phase then issues the requested number of closed-loop GET/PUT operations using the configured client-thread count.

## 4. Configuration

Part A requires the `server` object. The `load_balancer` object is accepted when present so the same config format can be reused by Part B; Part A does not use it. Part B validates its own load-balancer configuration separately.

## 5. Scheduling design

- **FCFS:** requests are served in admission order.
- **SJF:** smallest declared byte count first; no aging is used.
- **RR:** byte quantum Q=8192. GET service ends only at whole-line boundaries; unused allowance is forfeited. A line longer than Q is sent in full under A14. PUT service is byte-exact.
- **DRR:** allowance is deficit + Q; unused GET allowance is retained in the request's deficit. A14 is not needed.
- **State preservation:** requeued requests retain transfer offset, already-buffered PUT bytes and DRR deficit.
- **GET consistency:** the file is snapshotted at admission. PUTs are written to a temporary file and atomically renamed into place, so a concurrent GET never observes a partially written file.
- **Admission:** header parsing is performed by per-connection admission threads with a receive timeout, so a silent client does not block the accept loop indefinitely.
- **HEALTH:** answered immediately outside the scheduler queue and returns the current admitted-but-unserved queue depth.

## 6. Workload and experiments

The workload has three small (~1 KB), three medium (~30 KB), and three large (~150 KB) files. `large1.txt` is 153,599 bytes and contains one 9,001-byte line including its terminating newline, so it is longer than Q. The other files contain ordinary 60–80-byte lines.

Required runs, each with 2000 requests:

```text
fcfs_1thread   FCFS, 1 server thread
fcfs_4threads  FCFS, 4 server threads
sjf_4threads   SJF, 4 server threads
rr_1thread     RR, 1 server thread, Q=8192
rr_4threads    RR, 4 server threads, Q=8192
drr_4threads   DRR, 4 server threads, Q=8192
```

All six final runs completed 2000/2000 requests successfully. Their metrics are under `results/part_a/`.

## 7. Metrics and analysis

The server writes exactly:

```text
request_id,op,filename,bytes,rounds,forfeited_bytes,arrival_ns,start_ns,finish_ns
```

The analysis under `results/part_a/analysis/` reports waiting p50/p99, throughput, and reference-configuration normalized slowdown. Percentiles use nearest-rank. The top-level directory also contains the required PNG plots.

For the reference RR run, `large1.txt` produced 110 GETs and therefore 110 A14 oversized-line events. DRR produced zero A14 events. RR forfeited 201,381 bytes in the Large class and 34,180 bytes in the Medium class; DRR forfeited zero bytes.

## 8. Reproduction

The exact final experiment CSVs and derived analysis files are included. To reproduce a run, copy the nine workload files into a clean server storage directory, start the server with the appropriate policy, and run the client from a separate working directory so downloaded GET files do not alter `workload/`.

## 9. Submission contents

- Source code, headers and Makefile.
- README and configuration files.
- Workload/test files.
- Six per-run metrics CSVs.
- Derived analysis CSVs and PNG plots.
- `partA_Report.pdf` (6 pages; within the 6-page limit).
