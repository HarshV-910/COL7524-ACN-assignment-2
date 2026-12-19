#include <arpa/inet.h>
#include <atomic>
#include <array>
#include "simple_json.hpp"
#include <chrono>
#include <climits>
#include <csignal>
#include <cstring>
#include <fstream>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <netinet/in.h>
#include <sys/select.h>
#include <string>
#include <thread>
#include <unistd.h>
#include <vector>

using namespace std;

struct Backend {
    string ip;
    int port = 0;

    atomic<bool> healthy{false};
    atomic<int> queue_depth{INT_MAX};
    atomic<int> inflight{0};

    mutex log_mutex;
};

struct Config {
    string lb_ip;
    int lb_port = 0;
    int health_interval_ms = 1000;
    array<Backend, 4> backends;
};

static atomic<bool> running(true);
static mutex cout_mutex;
static mutex file_mutex;

static string algorithm_name;
static Config cfg;

static atomic<long long> forwarded[4];

static int create_server_socket(const string& ip, int port) {
    int fd = socket(AF_INET, SOCK_STREAM, 0);
    if (fd < 0) {
        perror("socket");
        return -1;
    }

    int opt = 1;
    setsockopt(fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(port);

    if (inet_pton(AF_INET, ip.c_str(), &addr.sin_addr) <= 0) {
        cerr << "error: invalid IP " << ip << "\n";
        close(fd);
        return -1;
    }

    if (bind(fd, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) < 0) {
        perror("bind");
        close(fd);
        return -1;
    }

    if (listen(fd, 128) < 0) {
        perror("listen");
        close(fd);
        return -1;
    }

    return fd;
}

static bool send_all(int fd, const char* data, size_t len) {
    size_t sent = 0;

    while (sent < len) {
        ssize_t n = send(fd, data + sent, len - sent, MSG_NOSIGNAL);

        if (n <= 0)
            return false;

        sent += static_cast<size_t>(n);
    }

    return true;
}

static bool send_string(int fd, const string& s) {
    return send_all(fd, s.data(), s.size());
}

static bool recv_exact(int fd, char* data, size_t len) {
    size_t received = 0;

    while (received < len) {
        ssize_t n = recv(fd, data + received, len - received, 0);

        if (n <= 0)
            return false;

        received += static_cast<size_t>(n);
    }

    return true;
}

static bool recv_line(int fd, string& line) {
    line.clear();

    while (true) {
        char c;
        ssize_t n = recv(fd, &c, 1, 0);

        if (n <= 0)
            return false;

        if (c == '\n')
            return true;

        line.push_back(c);

        if (line.size() > 1024)
            return false;
    }
}

static bool recv_line_deadline(int fd, string& line, int timeout_ms) {
    line.clear();
    const auto deadline = chrono::steady_clock::now() + chrono::milliseconds(timeout_ms);
    while (true) {
        auto now = chrono::steady_clock::now();
        if (now >= deadline) return false;
        auto remaining = chrono::duration_cast<chrono::microseconds>(deadline - now).count();
        timeval tv{};
        tv.tv_sec = static_cast<long>(remaining / 1000000);
        tv.tv_usec = static_cast<long>(remaining % 1000000);
        fd_set set;
        FD_ZERO(&set);
        FD_SET(fd, &set);
        int ready = select(fd + 1, &set, nullptr, nullptr, &tv);
        if (ready <= 0) return false;
        char c;
        ssize_t n = recv(fd, &c, 1, 0);
        if (n <= 0) return false;
        if (c == '\n') return true;
        line.push_back(c);
        if (line.size() > 1024) return false;
    }
}

static bool parse_response_header(
    const string& line,
    string& status,
    long long& value
) {
    size_t p = line.find(' ');

    if (p == string::npos)
        return false;

    status = line.substr(0, p);

    try {
        value = stoll(line.substr(p + 1));
    } catch (...) {
        return false;
    }

    return true;
}

static bool connect_backend(
    const Backend& backend,
    int& fd,
    int timeout_ms
) {
    fd = socket(AF_INET, SOCK_STREAM, 0);

    if (fd < 0)
        return false;

    timeval tv{};
    tv.tv_sec = timeout_ms / 1000;
    tv.tv_usec = (timeout_ms % 1000) * 1000;

    setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
    setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_port = htons(backend.port);

    if (inet_pton(AF_INET, backend.ip.c_str(), &addr.sin_addr) <= 0) {
        close(fd);
        fd = -1;
        return false;
    }

    if (connect(
            fd,
            reinterpret_cast<sockaddr*>(&addr),
            sizeof(addr)
        ) < 0) {
        close(fd);
        fd = -1;
        return false;
    }

    return true;
}

static void write_health_log(
    int index,
    const string& status,
    long long rtt_ms,
    int queue_depth
) {
    lock_guard<mutex> lock(file_mutex);

    string filename;

    if (algorithm_name == "queue_depth")
        filename = "logs/health_queue_depth.csv";
    else
        filename = "logs/health_inflight.csv";

    ofstream out(filename, ios::app);

    if (!out)
        return;

    static bool initialized_queue = false;
    static bool initialized_inflight = false;

    bool& initialized =
        (algorithm_name == "queue_depth")
            ? initialized_queue
            : initialized_inflight;

    if (!initialized) {
        out << "timestamp,backend,status,rtt_ms,queue_depth\n";
        initialized = true;
    }

    auto now = chrono::duration_cast<chrono::milliseconds>(
        chrono::system_clock::now().time_since_epoch()
    ).count();

    out << now << ",backend" << (index + 1)
        << "," << status
        << "," << rtt_ms
        << "," << queue_depth
        << "\n";
}

static void health_probe(int index) {
    Backend& backend = cfg.backends[index];

    auto start = chrono::steady_clock::now();

    int fd = -1;

    bool ok = connect_backend(
        backend,
        fd,
        cfg.health_interval_ms
    );

    if (!ok) {
        auto end = chrono::steady_clock::now();

        long long rtt =
            chrono::duration_cast<chrono::milliseconds>(
                end - start
            ).count();

        backend.healthy.store(false);
        backend.queue_depth.store(INT_MAX);

        write_health_log(
            index,
            "down",
            rtt,
            -1
        );

        return;
    }

    bool success = true;
    int qdepth = -1;

    if (!send_string(fd, "HEALTH\n")) {
        success = false;
    }

    if (success) {
        string line;

        if (!recv_line_deadline(fd, line, cfg.health_interval_ms)) {
            success = false;
        } else {
            string status;
            long long value;

            if (!parse_response_header(line, status, value)) {
                success = false;
            } else if (status != "OK" || value < 0) {
                success = false;
            } else {
                qdepth = static_cast<int>(value);
            }
        }
    }

    close(fd);

    auto end = chrono::steady_clock::now();

    long long rtt =
        chrono::duration_cast<chrono::milliseconds>(
            end - start
        ).count();

    if (success) {
        backend.healthy.store(true);
        backend.queue_depth.store(qdepth);

        write_health_log(
            index,
            "healthy",
            rtt,
            qdepth
        );
    } else {
        backend.healthy.store(false);
        backend.queue_depth.store(INT_MAX);

        write_health_log(
            index,
            "down",
            rtt,
            -1
        );
    }
}

static void health_loop() {
    while (running.load()) {
        array<thread, 4> threads;

        for (int i = 0; i < 4; ++i) {
            threads[i] = thread(
                health_probe,
                i
            );
        }

        for (auto& t : threads)
            t.join();

        for (
            int waited = 0;
            waited < cfg.health_interval_ms &&
            running.load();
            waited += 10
        ) {
            this_thread::sleep_for(
                chrono::milliseconds(10)
            );
        }
    }
}

static atomic<unsigned int> queue_depth_tie_cursor{0};

static int select_queue_depth() {
    int min_depth = INT_MAX;

    // First find the minimum LAST-REPORTED queue depth.
    for (int i = 0; i < 4; ++i) {
        if (!cfg.backends[i].healthy.load())
            continue;

        int depth = cfg.backends[i].queue_depth.load();

        if (depth < min_depth)
            min_depth = depth;
    }

    if (min_depth == INT_MAX)
        return -1;

    // If several backends have the same minimum depth,
    // rotate the starting point so we don't always choose backend 1.
    unsigned int start =
        queue_depth_tie_cursor.fetch_add(1) % 4;

    for (int offset = 0; offset < 4; ++offset) {
        int i = (start + offset) % 4;

        if (!cfg.backends[i].healthy.load())
            continue;

        if (cfg.backends[i].queue_depth.load() == min_depth)
            return i;
    }

    return -1;
}

static int select_inflight() {
    int best = -1;
    int best_value = INT_MAX;

    for (int i = 0; i < 4; ++i) {
        if (!cfg.backends[i].healthy.load())
            continue;

        int value = cfg.backends[i].inflight.load();

        if (value < best_value) {
            best_value = value;
            best = i;
        }
    }

    return best;
}

static int select_backend() {
    if (algorithm_name == "queue_depth")
        return select_queue_depth();

    return select_inflight();
}

static bool send_error(int client_fd, const string& reason) {
    return send_string(
        client_fd,
        "ERR " + reason + "\n"
    );
}

static bool forward_request(
    int client_fd,
    int backend_index,
    const string& request_line
) {
    Backend& backend = cfg.backends[backend_index];

    int backend_fd = -1;

    if (!connect_backend(
            backend,
            backend_fd,
            30000
        )) {
        backend.healthy.store(false);

        send_error(
            client_fd,
            "backend unavailable"
        );

        return false;
    }

    backend.inflight.fetch_add(1);
    forwarded[backend_index].fetch_add(1);

    bool success = true;
    bool client_response_started = false;

    if (request_line.rfind("GET ", 0) == 0) {
        string backend_request = request_line + "\n";

        if (!send_string(
                backend_fd,
                backend_request
            )) {
            success = false;
        }

        string response_line;

        if (success &&
            !recv_line(
                backend_fd,
                response_line
            )) {
            success = false;
        }

        string status;
        long long value = 0;

        if (success &&
            !parse_response_header(
                response_line,
                status,
                value
            )) {
            success = false;
        }

        if (success &&
            status != "OK") {
            send_string(
                client_fd,
                response_line + "\n"
            );
            success = true;
        } else if (success && value >= 0) {
            if (!send_string(
                    client_fd,
                    response_line + "\n"
                )) {
                success = false;
            } else {
                client_response_started = true;
                vector<char> data(
                    static_cast<size_t>(value)
                );

                if (!data.empty() &&
                    !recv_exact(
                        backend_fd,
                        data.data(),
                        data.size()
                    )) {
                    success = false;
                } else if (
                    !data.empty() &&
                    !send_all(
                        client_fd,
                        data.data(),
                        data.size()
                    )
                ) {
                    success = false;
                }
            }
        } else {
            success = false;
        }
    } else if (request_line.rfind("PUT ", 0) == 0) {
        string backend_request = request_line + "\n";

        /*
         * PUT protocol:
         *
         * Client -> LB:     PUT <name> <bytes>\n
         * LB -> backend:    PUT <name> <bytes>\n
         * Backend -> LB:    OK 0\n
         * LB -> client:     OK 0\n
         * Client -> LB:     exact body bytes
         * LB -> backend:    exact body bytes
         * Backend -> LB:    OK 0\n
         * LB -> client:     OK 0\n
         */

        if (!send_string(
                backend_fd,
                backend_request
            )) {
            success = false;
        }

        string response_line;
        string status;
        long long value = 0;

        // Wait for backend's first OK 0.
        if (success &&
            !recv_line(
                backend_fd,
                response_line
            )) {
            success = false;
        }

        if (success &&
            !parse_response_header(
                response_line,
                status,
                value
            )) {
            success = false;
        }

        if (success &&
            (status != "OK" || value != 0)) {
            success = false;
        }

        // Tell client that backend is ready for the body.
        if (success &&
            !send_string(
                client_fd,
                "OK 0\n"
            )) {
            success = false;
        } else if (success) {
            client_response_started = true;
        }

        long long body_size = 0;

        if (success) {
            size_t space = request_line.find(' ');

            if (space == string::npos) {
                success = false;
            } else {
                size_t space2 =
                    request_line.find(' ', space + 1);

                if (space2 == string::npos) {
                    success = false;
                } else {
                    try {
                        body_size = stoll(
                            request_line.substr(
                                space2 + 1
                            )
                        );
                    } catch (...) {
                        success = false;
                    }
                }
            }
        }

        if (success && body_size < 0)
            success = false;

        if (success) {
            vector<char> body(
                static_cast<size_t>(body_size)
            );

            if (!body.empty() &&
                !recv_exact(
                    client_fd,
                    body.data(),
                    body.size()
                )) {
                success = false;
            }

            if (success &&
                !body.empty() &&
                !send_all(
                    backend_fd,
                    body.data(),
                    body.size()
                )) {
                success = false;
            }
        }

        // Backend sends final OK 0 after receiving body.
        if (success &&
            !recv_line(
                backend_fd,
                response_line
            )) {
            success = false;
        }

        if (success &&
            !parse_response_header(
                response_line,
                status,
                value
            )) {
            success = false;
        }

        if (success &&
            status == "OK") {
            if (!send_string(
                    client_fd,
                    response_line + "\n"
                )) {
                success = false;
            }
        } else if (success) {
            send_string(
                client_fd,
                response_line + "\n"
            );
        }
    } else {
        send_error(
            client_fd,
            "unsupported request"
        );
        success = false;
    }

    close(backend_fd);

    backend.inflight.fetch_sub(1);

    if (!success && !client_response_started) {
        send_error(
            client_fd,
            "backend communication failure"
        );
    }

    return success;
}




static void client_thread(int client_fd) {
    string request_line;

    if (!recv_line(
            client_fd,
            request_line
        )) {
        close(client_fd);
        return;
    }

    int backend_index = select_backend();

    if (backend_index < 0) {
        send_error(
            client_fd,
            "no healthy backend"
        );

        close(client_fd);
        return;
    }

    forward_request(
        client_fd,
        backend_index,
        request_line
    );

    close(client_fd);
}

static bool load_config(
    const string& filename
) {
    simplejson::Value root;
    try {
        root = simplejson::parse_file(filename);
    } catch (const exception& e) {
        cerr << "error: malformed JSON\n";
        return false;
    }

    try {
        if (!root.is_object())
            throw runtime_error("top-level JSON value must be an object");

        const simplejson::Value lb = simplejson::required_object(root, "load_balancer", "load_balancer");
        cfg.lb_ip = simplejson::required_string(lb, "ip", "load_balancer.ip");
        cfg.lb_port = simplejson::required_int(lb, "port", "load_balancer.port");
        cfg.health_interval_ms = simplejson::required_int(lb, "health_interval_ms", "load_balancer.health_interval_ms");

        if (cfg.health_interval_ms <= 0)
            throw runtime_error("invalid field 'load_balancer.health_interval_ms'");

        const simplejson::Value backendsValue = simplejson::required_array(lb, "backends", "load_balancer.backends");
        const auto& backends = backendsValue.array();
        if (backends.size() != 4)
            throw runtime_error("invalid field 'load_balancer.backends'");

        for (size_t i = 0; i < 4; ++i) {
            const auto& b = backends[i];
            const string prefix = "load_balancer.backends[" + to_string(i) + "]";
            if (!b.is_object())
                throw runtime_error("invalid field '" + prefix + "'");
            cfg.backends[i].ip = simplejson::required_string(b, "ip", prefix + ".ip");
            cfg.backends[i].port = simplejson::required_int(b, "port", prefix + ".port");
            cfg.backends[i].healthy.store(false);
            cfg.backends[i].queue_depth.store(INT_MAX);
            cfg.backends[i].inflight.store(0);
        }
    } catch (const exception& e) {
        cerr << "error: " << e.what() << "\n";
        return false;
    }
    return true;
}

static void signal_handler(int) {
    running.store(false);
}

int main(int argc, char* argv[]) {
    if (argc != 3) {
        cerr
            << "usage: " << argv[0]
            << " <config.json> <queue_depth|inflight>\n";
        return 1;
    }

    algorithm_name = argv[2];

    if (algorithm_name != "queue_depth" &&
        algorithm_name != "inflight") {
        cerr
            << "error: unknown algorithm '"
            << algorithm_name
            << "'; use queue_depth or inflight\n";
        return 1;
    }

    if (!load_config(argv[1]))
        return 1;

    std::filesystem::create_directories("logs");

    for (auto& count : forwarded)
        count.store(0);

    signal(SIGINT, signal_handler);
    signal(SIGTERM, signal_handler);

    int server_fd = create_server_socket(
        cfg.lb_ip,
        cfg.lb_port
    );

    if (server_fd < 0)
        return 1;

    cout << "Load balancer\n";
    cout << "Config: " << argv[1] << "\n";
    cout << "Algorithm: "
         << algorithm_name << "\n";
    cout << "Listening on "
         << cfg.lb_ip << ":"
         << cfg.lb_port << "\n";

    thread health_thread(health_loop);

    vector<thread> workers;

    while (running.load()) {
        fd_set read_fds;
        FD_ZERO(&read_fds);
        FD_SET(server_fd, &read_fds);

        timeval timeout{};
        timeout.tv_sec = 1;
        timeout.tv_usec = 0;

        int ready = select(
            server_fd + 1,
            &read_fds,
            nullptr,
            nullptr,
            &timeout
        );

        if (ready < 0) {
            if (!running.load())
                break;
            continue;
        }

        if (ready == 0)
            continue;

        if (!FD_ISSET(server_fd, &read_fds))
            continue;

        sockaddr_in client_addr{};
        socklen_t client_len =
            sizeof(client_addr);

        int client_fd = accept(
            server_fd,
            reinterpret_cast<sockaddr*>(&client_addr),
            &client_len
        );

        if (client_fd < 0) {
            if (!running.load())
                break;
            continue;
        }

        workers.emplace_back(
            client_thread,
            client_fd
        );
    }

    close(server_fd);

    running.store(false);

    if (health_thread.joinable())
        health_thread.join();

    for (auto& worker : workers) {
        if (worker.joinable())
            worker.join();
    }

    cout << "\nForwarded request counts:\n";

    for (int i = 0; i < 4; ++i) {
        cout << "backend" << (i + 1)
             << ": "
             << forwarded[i].load()
             << "\n";
    }

    return 0;
}
