// trio: цикл обмена трёх ПК по «сырому» Ethernet.
//   узел 1 -> всем: блок 1024 Б;  узел 2 -> узлу 3: свой частичный результат;
//   узел 3 -> узлу 1: оба результата. Узел 1 проверяет их и меряет время.
// Все кадры идут на один групповой MAC, поэтому адреса настраивать не нужно.
// Целостность кадра проверяет сетевая карта (FCS), отдельный CRC не считается.
#include <arpa/inet.h>
#include <fcntl.h>
#include <net/if.h>
#include <sys/ioctl.h>
#include <netpacket/packet.h>
#include <poll.h>
#include <sched.h>
#include <sys/mman.h>
#include <sys/socket.h>
#include <unistd.h>
#include <algorithm>
#include <cerrno>
#include <csignal>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <ctime>
#include <vector>

constexpr uint16_t kEtherType = 0x88B6;
constexpr uint8_t kGroup[6] = {0x03, 0x54, 0x52, 0x49, 0x4f, 0x01};
constexpr size_t kWords = 128;                 // 1024 байта
constexpr uint64_t kLimit = 200000, kLost = 2000000, kWarmup = 1000;
enum Type : uint8_t { HELLO = 1, DATA, PART, DONE, STOP };

struct __attribute__((packed)) Frame {
    uint8_t dst[6], src[6];
    uint16_t ether;
    uint8_t type, node;
    uint32_t seq;
    uint64_t a, b;                             // частичные результаты узлов 2 и 3
    uint64_t data[kWords];
};
constexpr size_t kShort = offsetof(Frame, data);

static volatile sig_atomic_t stopped = 0;
static bool test_mode = false;                  // CPU=-1: узлы могут делить одно ядро
static void on_signal(int) { stopped = 1; }
static void die(const char* what) { std::perror(what); std::exit(2); }

static uint64_t now() {
    timespec t{};
    clock_gettime(CLOCK_MONOTONIC_RAW, &t);
    return uint64_t(t.tv_sec) * 1000000000ULL + t.tv_nsec;
}

static uint64_t work(const uint64_t* d, uint64_t node) {   // 4 прохода по блоку
    uint64_t h = 0x9E3779B97F4A7C15ULL * node;
    for (int pass = 0; pass < 4; ++pass)
        for (size_t i = 0; i < kWords; ++i) {
            h ^= d[i] + pass;
            h *= 0x100000001B3ULL;
            h ^= h >> 29;
        }
    return h;
}

static int open_port(const char* name) {
    const int fd = socket(AF_PACKET, SOCK_RAW | SOCK_NONBLOCK, htons(kEtherType));
    if (fd < 0) die("socket (нужен sudo)");
    sockaddr_ll addr{};
    addr.sll_family = AF_PACKET;
    addr.sll_protocol = htons(kEtherType);
    addr.sll_ifindex = if_nametoindex(name);
    if (!addr.sll_ifindex || bind(fd, (sockaddr*)&addr, sizeof addr)) die("порт");
    packet_mreq group{};
    group.mr_ifindex = addr.sll_ifindex;
    group.mr_type = PACKET_MR_MULTICAST;
    group.mr_alen = 6;
    std::memcpy(group.mr_address, kGroup, 6);
    if (setsockopt(fd, SOL_PACKET, PACKET_ADD_MEMBERSHIP, &group, sizeof group)) die("multicast");
    const int one = 1;
    setsockopt(fd, SOL_PACKET, PACKET_QDISC_BYPASS, &one, sizeof one);   // мимо очереди ядра
    return fd;
}

static void send_frame(int fd, Frame& f, uint8_t type, size_t len) {
    f.type = type;
    if (send(fd, &f, len, 0) != ssize_t(len) && errno != ENOBUFS) die("send");
}

static bool receive(int fd, Frame& f) {
    if (test_mode) { pollfd p{fd, POLLIN, 0}; poll(&p, 1, 1); }
    const ssize_t n = recv(fd, &f, sizeof f, 0);
    if (n < 0 && errno != EAGAIN && errno != EINTR) die("recv");
    return n >= ssize_t(kShort);
}

static void realtime(int cpu) {
    cpu_set_t set;
    CPU_ZERO(&set);
    CPU_SET(cpu, &set);
    if (sched_setaffinity(0, sizeof set, &set)) die("affinity");
    sched_param p{};
    p.sched_priority = 80;
    if (sched_setscheduler(0, SCHED_FIFO, &p)) die("SCHED_FIFO");
    if (mlockall(MCL_CURRENT | MCL_FUTURE)) die("mlockall");
    static const int fd = open("/dev/cpu_dma_latency", O_WRONLY);    // без глубокого сна CPU
    const int32_t zero = 0;
    if (fd < 0 || write(fd, &zero, 4) != 4) die("cpu_dma_latency");
}

static int responder(int fd, int node, Frame& out) {
    Frame in{};
    uint64_t data[kWords];
    uint64_t own = 0, other = 0, hello = 0, last = now();
    uint32_t data_seq = 0, part_seq = 0, done_seq = 0;
    while (!stopped) {
        const uint64_t t = now();
        if (!data_seq && t > hello) { send_frame(fd, out, HELLO, 60); hello = t + 100000000; }
        if (data_seq && t - last > 30000000000ULL) return 1;      // узел 1 пропал
        if (!receive(fd, in)) continue;
        if (in.type == STOP && in.node == 1) return 0;
        if (in.type == DATA && in.node == 1) {
            last = t;
            data_seq = in.seq;
            std::memcpy(data, in.data, sizeof data);
            own = work(data, node);
            if (node == 2) { out.seq = data_seq; out.a = own; send_frame(fd, out, PART, 60); }
        } else if (in.type == PART && in.node == 2) {
            part_seq = in.seq;
            other = in.a;
        }
        if (node == 3 && data_seq && data_seq == part_seq && data_seq != done_seq) {
            out.seq = done_seq = data_seq;
            out.a = other;
            out.b = own;
            send_frame(fd, out, DONE, 60);
        }
    }
    return 0;
}

static int coordinator(int fd, Frame& out, uint64_t seconds) {
    Frame in{};
    bool ready[4] = {};
    for (uint64_t end = now() + 30000000000ULL; !(ready[2] && ready[3]);) {
        if (stopped || now() > end) { std::puts("нет ответа узлов 2 и 3"); return 2; }
        if (receive(fd, in) && in.type == HELLO && in.node <= 3) ready[in.node] = true;
    }
    std::vector<uint32_t> times;
    times.reserve(seconds * 20000);              // память выделена до замера
    uint64_t lost = 0, bad = 0, over = 0, worst = 0, sum = 0, end = 0;
    for (uint32_t seq = 1; !stopped; ++seq) {
        if (seq == kWarmup + 1) end = now() + seconds * 1000000000ULL;
        if (end && now() >= end) break;          // начатый цикл всегда доводится до конца
        for (size_t i = 0; i < kWords; ++i) out.data[i] = seq * 0x9E3779B97F4A7C15ULL + i;
        out.seq = seq;
        const uint64_t t0 = now();
        send_frame(fd, out, DATA, sizeof out);
        uint64_t t = t0;
        bool got = false;
        while (!got && (t = now()) - t0 < (test_mode ? 100000000 : kLost))
            got = receive(fd, in) && in.type == DONE && in.node == 3 && in.seq == seq;
        t = now();
        if (seq <= kWarmup) continue;
        if (!got) { ++lost; continue; }
        const uint64_t d = t - t0;
        uint64_t block[kWords];
        std::memcpy(block, out.data, sizeof block);
        if (in.a != work(block, 2) || in.b != work(block, 3)) ++bad;
        over += d > kLimit;
        worst = std::max(worst, d);
        sum += d;
        times.push_back(uint32_t(d));
    }
    for (int i = 0; i < 5; ++i) { send_frame(fd, out, STOP, 60); usleep(1000); }

    FILE* csv = std::fopen("trio_all_cycles.csv", "w");
    if (!csv) die("csv");
    std::fputs("n,duration_ns\n", csv);
    for (size_t i = 0; i < times.size(); ++i) std::fprintf(csv, "%zu,%u\n", i + 1, times[i]);
    std::fclose(csv);
    const size_t n = times.size();
    std::sort(times.begin(), times.end());
    const bool pass = n && !over && !lost && !bad && !stopped;
    std::printf("cycles=%zu warmup_not_counted=%llu\nlost=%llu\nbad=%llu\nover_200us=%llu\n"
                "avg_ns=%llu\np999_ns=%u\nmax_ns=%llu\nRESULT=%s\n",
                n, (unsigned long long)kWarmup, (unsigned long long)lost, (unsigned long long)bad,
                (unsigned long long)over, (unsigned long long)(n ? sum / n : 0),
                n ? times[n * 999 / 1000] : 0, (unsigned long long)worst, pass ? "PASS" : "FAIL");
    return pass ? 0 : 1;
}

int main(int argc, char** argv) {
    if (argc < 4) {
        std::puts("sudo ./trio УЗЕЛ(1|2|3) ПОРТ CPU [секунды]   (CPU=-1: проверка без realtime)");
        return 2;
    }
    const int node = std::atoi(argv[1]), cpu = std::atoi(argv[3]);
    const long seconds = argc > 4 ? std::atol(argv[4]) : 600;
    test_mode = cpu < 0;
    if (node < 1 || node > 3 || seconds < 1 || seconds > 3600) return 2;
    signal(SIGINT, on_signal);
    signal(SIGTERM, on_signal);
    const int fd = open_port(argv[2]);
    static Frame out{};
    std::memcpy(out.dst, kGroup, 6);
    ifreq req{};                                  // свой MAC: с нулевым коммутатор отбросит кадр
    std::snprintf(req.ifr_name, IFNAMSIZ, "%s", argv[2]);
    if (ioctl(fd, SIOCGIFHWADDR, &req)) die("MAC");
    std::memcpy(out.src, req.ifr_hwaddr.sa_data, 6);
    out.ether = htons(kEtherType);
    out.node = uint8_t(node);
    if (cpu >= 0) realtime(cpu);
    return node == 1 ? coordinator(fd, out, seconds) : responder(fd, node, out);
}
