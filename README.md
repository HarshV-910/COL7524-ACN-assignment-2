# TCP File Server, Request Scheduling and Load Balancing

**COL7524 — Advanced Computer Networks, IIT Delhi | Assignment 2**

This coursework project investigates two levels of network scheduling. Part A implements a multithreaded TCP file server and decides which pending request should receive service next. Part B places a load balancer in front of four instances of that server and decides which backend should receive each client request.

The project is implemented in C++17 using POSIX sockets and standard C++ threads. Each part includes its original report, configuration, workload and experimental evidence.

- [Assignment specification](given/assignment2_guide.pdf)
- [Part A — Link Scheduling](2026MCS2261_2026MCS2264_A/README.md) · [Report](2026MCS2261_2026MCS2264_A/ACN_partA_report.pdf)
- [Part B — Load Balancing](2026MCS2261_2026MCS2264_B/README.md) · [Report](2026MCS2261_2026MCS2264_B/ACN_partB_report.pdf)

## Part A — Multithreaded TCP file server

A client can upload a file (PUT), download a file (GET), or generate a concurrent workload. Unlike a server where every connection is immediately served by an independent thread, this server maintains an explicit shared queue of admitted requests. A configurable scheduling policy determines which request a worker serves.

### Architecture and request flow

```text
                 TCP connections
Client threads --------------------> Acceptor
                                        |
                              Admission threads
                         Parse header, determine size
                                        |
                         Shared scheduler request deque
                              |          |          |
                           Worker 1   Worker 2   Worker N
                              |          |          |
                         File reads / writes / responses
                                        |
                             Per-request metrics CSV
```

1. The acceptor receives client connections. An admission thread reads and validates each header with a receive timeout so a silent connection does not block all other admissions.
2. GET requests use the current file size; PUT requests use the declared byte count. The request and its persistent transfer state are added to the scheduler.
3. Worker threads take requests from the shared queue. RR and DRR workers requeue unfinished requests after a byte-based service round.
4. The server records admission, first service and completion timing, along with bytes transferred, rounds and unused RR allowance. HEALTH requests bypass the queue and return its current depth.

### TCP protocol

The connection carries one request. Headers end with a newline; file bodies use the exact byte count specified in the header.

| Request | Exchange |
| --- | --- |
| `GET <name>` | Server responds with `OK <bytes>`, then sends that many bytes. |
| `PUT <name> <bytes>` | Server acknowledges, receives the body and sends a final acknowledgment. |
| `HEALTH` | Server returns `OK <queue_depth>` without waiting behind scheduled requests. |

The protocol helpers handle partial socket writes and preserve bytes that arrive in the same receive call as a header. GET responses retain a snapshot of the file and PUTs are saved through a temporary file and atomic rename.

### Scheduling algorithms

| Policy | Selection and service | Trade-off |
| --- | --- | --- |
| FCFS (First Come, First Served) | Pop the oldest admitted request and serve it to completion. | Simple; long requests may delay short ones. |
| SJF (Shortest Job First) | Scan the queue for the smallest remaining byte count; use request ID to break ties. | Favors small requests; large requests can starve. |
| RR (Round Robin) | Serve up to the byte quantum Q and append an unfinished request to the tail. | Interleaves transfers; unused allowance is forfeited. |
| DRR (Deficit Round Robin) | Serve with Q plus the request's accumulated deficit; retain unused allowance. | Recovers unused byte allowance across rounds, including long lines. |

The reference experiments use **Q = 8,192 bytes**. GET rounds preserve whole-line boundaries, whereas PUT rounds are byte-exact. In RR, a line larger than Q is served in full using the assignment's oversized-line rule. In DRR, the deficit grows across rounds until the line fits; the oversized-line escape is not needed. The byte offset, buffered data and deficit survive preemption.

### Data structures and concurrency

| Structure | Use |
| --- | --- |
| `std::deque<std::shared_ptr<ScheduledRequest>>` | Shared pending-request queue; efficient front removal and tail insertion. FCFS/RR/DRR selection is O(1); SJF scans and erases in O(n). |
| `ScheduledRequest` | Socket, operation, file name, remaining bytes, offsets, round count, deficit, buffered GET/PUT data and timestamps. Shared ownership preserves state between rounds. |
| `std::vector<std::thread>` | Worker pool, admission threads and concurrent load-client threads. |
| `std::vector<std::filesystem::path>` | Workload files discovered by the load client. |
| `std::string` | Header parsing, transfer buffers and packetized GET data. |
| `std::set<int>` | Unique ports used by the internal seed-phase markers. |
| `std::mutex`, `std::condition_variable` | Protect scheduler operations, make idle workers wait and serialize metrics writes. |
| `std::atomic` | Request IDs, request counters, shutdown state and one-time metrics recording. |

### Measured results

The original six experiments each completed 2,000 requests. The workload contains three small (~1 KB), three medium (~30 KB) and three large (~150 KB) text files, including an oversized line in `large1.txt`. The client uses eight concurrent closed-loop threads.

| Policy | Workers | Waiting p50 (µs) | Waiting p99 (µs) | Throughput (req/s) |
| --- | ---: | ---: | ---: | ---: |
| FCFS | 1 | 3001.52 | 7949.52 | 2006.37 |
| FCFS | 4 | 230.51 | 1467.10 | 6151.63 |
| SJF | 4 | 131.25 | 2050.90 | 6307.10 |
| RR | 1 | 483.37 | 987.77 | 1652.54 |
| RR | 4 | 64.61 | 419.45 | 5762.45 |
| DRR | 4 | 72.76 | 362.94 | 5082.87 |

In the recorded four-worker runs, RR forfeited 235,561 bytes while DRR forfeited zero. DRR had the lowest p99 waiting time, and SJF had the highest measured throughput. These results illustrate the trade-off between waiting time, throughput and fairness for this workload, not a universal ranking.

See [per-run metrics](2026MCS2261_2026MCS2264_A/results/part_a/analysis/per_run_required_metrics.csv) and [normalized slowdown](2026MCS2261_2026MCS2264_A/results/part_a/analysis/normalized_slowdown.csv).

## Part B — Concurrent TCP load balancer

Part B uses the same Part A client and server protocol. A client connects to the load balancer on port 8000, and the load balancer selects one of four independent servers on ports 9001–9004.

```text
                       +--> Backend 1 (1 worker)
Client --> TCP LB -----+--> Backend 2 (4 workers)
                       +--> Backend 3 (4 workers)
                       +--> Backend 4 (4 workers)
                            ^
             Independent HEALTH probes and state updates
```

- **Queue-depth selection:** choose the healthy backend with the smallest last-reported queue depth. Equal-depth backends are selected using a rotating tie-break cursor. The state may be stale between probes.
- **In-flight selection:** choose the healthy backend with the fewest active exchanges as observed by the load balancer. Atomic counts are incremented after connecting and decremented on completion. Ties favor the first backend encountered in the scan.
- **Health monitoring:** four probe threads send HEALTH independently, with a configured 1,000 ms interval. Failed or invalid responses mark a backend down; a subsequent successful probe permits it to rejoin.
- **Concurrent forwarding:** separate client-handler threads forward GET/PUT headers, acknowledgments and byte-counted bodies. Errors before a response can be returned as ERR; interrupted responses are signaled by connection closure.
- **Logging:** health checks record timestamp, backend status, RTT and queue depth; shutdown reports per-backend forwarding counts.

The load balancer keeps a fixed `std::array<Backend, 4>` with atomic health, queue-depth and in-flight fields. Linear scans select a backend in O(B) time for B backends. A rotating atomic cursor resolves queue-depth ties; `std::vector<char>` buffers byte-counted bodies, and mutexes protect shared logging. The backends have independent storage directories; this experiment does not implement distributed file replication or transparent retries.

### Recorded load-balancing and fault experiment

All 1,000 measured requests succeeded in each selection-mode run; nine initial seed PUTs were counted by the load balancer as well.

| Policy | Backend 1 | Backend 2 | Backend 3 | Backend 4 |
| --- | ---: | ---: | ---: | ---: |
| Queue depth | 253 | 252 | 252 | 252 |
| In-flight | 249 | 303 | 253 | 204 |

In the original 5,000-request fault experiment, backend 1 was stopped and restarted. The recorded health detection delay was **537 ms** and re-entry delay was **1,005 ms**. 4,996 requests succeeded and four failed. This demonstrates failure detection and removal/re-entry from rotation, not zero-loss failover.

See [health/fault evidence](2026MCS2261_2026MCS2264_B/evidence/) and [Part B report](2026MCS2261_2026MCS2264_B/ACN_partB_report.pdf).

## Repository organization

| Path (within its respective part) | Purpose |
| --- | --- |
| Part A: `src/client/client.cpp` | GET, PUT and closed-loop multithreaded load generation. |
| Part A: `src/server/server.cpp` | TCP accept loop, header admission, worker lifecycle and graceful shutdown. |
| Part A: `src/server/request_handler.cpp/.hpp` | Transfer execution, line-aware GETs, exact-byte PUTs, round accounting and requeueing. |
| Part A: `src/server/server_runtime.hpp` | Shared runtime state, scheduler, metrics and request IDs. |
| Part A: `src/server/server_options.cpp/.hpp` | Command-line argument parsing and validation. |
| Part A: `src/server/metrics.hpp` | Thread-safe CSV instrumentation using a monotonic clock. |
| Part A: `src/scheduler/scheduler.cpp/.hpp`, `request.hpp` | Policy selection, shared queue and persistent request state. |
| Part A: `src/common/protocol.cpp/.hpp` | Framing, parsing and reliable send/receive helpers. |
| Part A: `src/common/config.cpp/.hpp`, `simple_json.hpp` | JSON configuration and vendored parser. |
| Part A: `src/common/socket_utils.cpp/.hpp` | Listening sockets, connections and receive timeouts. |
| Part A: `src/common/seed_control.cpp/.hpp` | Internal seed-phase markers; exclude initial seed requests from measurements. |
| Part A: `src/common/*_test.cpp` | Small configuration, protocol and socket test programs. |
| Part A: `src/server/server_basic_backup.cpp` | Earlier server backup; not used by the current Makefile. |
| Part A: `generate_workload.py`, `workload/` | File generation and existing small/medium/large text workloads. |
| Part A: `analyse_part_a.py`, `results/part_a/` | Derive waiting/turnaround statistics, throughput, slowdown and plots. |
| Part B: `load_balancer.cpp` | TCP forwarding, backend selection, concurrent health checks and counters. |
| Part B: `config.json`, `client_config.json`, `configs/` | LB listener, four backends and individual worker counts. |
| Part B: `scripts/start_backends.sh`, `scripts/stop_backends.sh` | Backend process startup/shutdown. |
| Part B: `partA/`, `backend_data/`, `workload/` | Reused binaries, separate backend file stores and test files. |
| Part B: `logs/`, `evidence/`, `plots/` | Recorded health checks, forwarding evidence, fault timestamps and plot. |

Both parts have a Makefile, their own detailed README and a PDF report.

## Build and run on Linux

Requirements: g++ with C++17 support, make, POSIX sockets and pthreads; Python 3 with pandas and matplotlib for analysis.

### Part A

From the repository root, run:

```bash
cd 2026MCS2261_2026MCS2264_A
make clean && make
mkdir -p data/server_storage data/workload_unique data/downloads
cp workload/*.txt data/workload_unique/
./server --sched rr --quantum 8192 --config config.json \
    --file data/server_storage --metrics-out metrics.csv
```

In another terminal opened in the Part A directory:

```bash
A="$PWD"
cd data/downloads
"$A/client" --config "$A/config.json" load "$A/data/workload_unique" --requests 2000
```

The repository stores both nested and flat copies of the workload; copying only the flat files avoids submitting duplicate inputs to the recursive load generator. The client seeds the server before the measured phase. For other policies, use the corresponding `--sched` flag; only RR and DRR take `--quantum`. Use `configs/config_1thread.json` for single-worker runs. The existing Part A README describes the experiments and the analysis CSV layout.

### Part B

From the repository root, rebuild Part A first if the checked-in binaries are not compatible with your machine. Then:

```bash
cd 2026MCS2261_2026MCS2264_B
make clean && make
# Optional: use locally rebuilt Part A binaries.
cp ../2026MCS2261_2026MCS2264_A/server ../2026MCS2261_2026MCS2264_A/client partA/
bash scripts/start_backends.sh
./load_balancer config.json inflight
```

In a separate terminal in the Part B directory, wait for the first successful health probes and run:

```bash
B="$PWD"
mkdir -p downloads
cd downloads
"$B/partA/client" --config "$B/client_config.json" load "$B/workload" --requests 1000
```

Use `queue_depth` instead of `inflight` to compare the two policies. Stop the load balancer with Ctrl+C, then stop the backend processes with `bash scripts/stop_backends.sh` from the Part B directory.

The results above are from the original checked-in coursework evidence; timing and throughput will vary when rerun on another machine.
