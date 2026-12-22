#ifndef IPC_PROTOCOL_H
#define IPC_PROTOCOL_H

#include <string>
#include <vector>
#include <sstream>
#include <cstring>
#include <cerrno>
#include <unistd.h>
#include <fcntl.h>
#include <sys/stat.h>

#define FIFO_M1_M2 "/tmp/g5_m1_m2.fifo"
#define FIFO_M2_M3 "/tmp/g5_m2_m3.fifo"
#define FIFO_M3_M1 "/tmp/g5_m3_m1.fifo"

struct ProcessInfo {
    int pid = 0;
    std::string name;
    double cpu_pct = 0.0;
    double mem_mb = 0.0;
    std::string state;
    std::string m3_status;
};

struct SystemStats {
    double total_cpu_pct = 0.0;
    double ram_used_mb = 0.0;
    double ram_total_mb = 0.0;
    std::vector<ProcessInfo> processes;
};

struct TraceJob {
    int job_id = 0;
    int burst_ms = 500;
    int cpu_need = 20;
    int mem_kb = 1024;
};

inline bool ensureFifoExists(const char* path) {
    if (mkfifo(path, 0666) == -1 && errno != EEXIST) {
        return false;
    }
    return true;
}

inline std::vector<std::string> splitPipe(const std::string& line, char delim = '|') {
    std::vector<std::string> parts;
    std::stringstream ss(line);
    std::string item;
    while (std::getline(ss, item, delim)) {
        parts.push_back(item);
    }
    return parts;
}

// Writes a line safely without blocking indefinitely; returns false & sets out_err on EPIPE/ENXIO
inline bool writeFifoLine(int fd, const std::string& msg, int& out_errno) {
    out_errno = 0;
    if (fd < 0) {
        out_errno = EBADF;
        return false;
    }
    std::string data = msg;
    if (data.empty() || data.back() != '\n') data.push_back('\n');
    ssize_t n = ::write(fd, data.c_str(), data.size());
    if (n < 0) {
        out_errno = errno;
        return false;
    }
    return true;
}


#endif // IPC_PROTOCOL_H
