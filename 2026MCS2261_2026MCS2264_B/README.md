# COL724 / COL7524 Assignment 2 — Part B
## Load Balancer

**Students:** Harsh Vekariya (2026MCS2261), Jeet Singh (2026MCS2264)

### Build

```bash
make clean
make
```

The load balancer builds with `g++ -std=c++17 -pthread`. The JSON parser is vendored as `simple_json.hpp`.

### Backends

`partA/server` is the unchanged Part A server binary used by all four backends. Start the four independent backends with:

```bash
./scripts/start_backends.sh
```

Backend 1 uses 1 server worker; backends 2–4 use 4 workers. All four use RR with Q=8192. The included `backend_data/` directories contain the seeded nine-file workload on every backend so that the original Part A client can use the LB transparently without relying on shared storage.

Stop them with:

```bash
./scripts/stop_backends.sh
```

### Load balancer

```bash
./load_balancer config.json queue_depth
./load_balancer config.json inflight
```

The LB listens on 127.0.0.1:8000. It creates `logs/` automatically.

- `queue_depth` uses only the latest queue depth from the periodic HEALTH probes.
- `inflight` uses the LB-local number of requests currently outstanding at each backend, updated on dispatch and completion.

Health probes run independently once per health interval (1000 ms). A failed or malformed probe marks a backend down; a later successful probe returns it to service. Request forwarding uses a longer I/O timeout than health probing so a slow backend is not incorrectly treated as a dead request exchange merely because its health deadline is short.

### Transparency test

The original Part A client binary is used unchanged except for its configuration file:

```bash
./partA/client --config client_config.json load workload --requests 1000
```

Both B13 runs completed all 1000 requested operations successfully. The nine seed PUTs are also forwarded, so each run reports 1009 forwarded requests at LB shutdown.

### B13 result

Backend 1 is deliberately slower (1 worker) while backends 2–4 use 4 workers. The final runs produced:

```text
queue_depth: backend1=253, backend2=252, backend3=252, backend4=252
inflight:    backend1=249, backend2=303, backend3=253, backend4=204
```

The queue-depth selector uses a once-per-interval snapshot and can therefore act on stale information between probes. The inflight selector uses state updated on each dispatch and completion.

### B14 fault injection

In the final run, backend1 was killed with `kill -9` while 5000 requests were in flight. The health interval was 1000 ms.

- Kill timestamp: 1790363998581 ms
- First DOWN observation: 1790363999118 ms
- Detection delay: 537 ms
- Restart timestamp: 1790363999124 ms
- First HEALTHY observation: 1790364000129 ms
- Re-entry delay: 1005 ms
- Client result: 4996 successful, 4 failed

The four failures occurred during the backend failure interval. A non-zero failure count is explicitly allowed by B14; after the failed probe, the backend was excluded from new selections, and after the successful probe it returned to service.

### Submission contents

- `load_balancer.cpp`, `Makefile`, `simple_json.hpp`
- Backend configuration and start/stop scripts
- Part A client/server binaries needed for the backend and transparency test
- The A27 workload and per-backend seeded data
- B13 health logs
- B14 fault/recovery logs
- B13 plot and `partB_Report.pdf`
