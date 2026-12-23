# Project G5 — System Monitor & Workload Replay

**Course:** Operating Systems Lab (CS325L-A / BSCSev-VA)  
**Group:** G05  
**Repository:** https://github.com/242796-hue/G5-System-Monitor-Workload-Replay  
**Final Branch:** `m3-controller`

## Team Members  
| Module | Member | Reg-ID | Branch | Components |
|--------|--------|--------|--------|------------|
| M1 | Hafsa | 242796 | `m1-monitor` | Live System Monitor (`proc_reader`), FIFO vs LRU graph, `xv6` `test_m1_stats` |
| M2 | Ayesha Naeem | 242823 | `m2-monitor` | Workload Recorder & Replay (`workload_job`), SJF vs RR graph, `xv6` `test_m2_trace` |
| M3 | Wayez | 242799 | `m3-controller` | Process Controller (`renice_helper`), Banker's + WFG, `xv6` `test_m3_prio` |

## Repository Structure
```text
G5-System-Monitor-Workload-Replay/
├── linux_app/
│   ├── CMakeLists.txt
│   ├── include/          # ipc_protocol.h, signal_bus.h, m1/m2/m3 headers
│   ├── helpers/          # proc_reader.c, workload_job.c, renice_helper.c
│   ├── src/              # main.cpp, mainwindow.*, m1/m2/m3 implementation
│   │   └── gui/          # simple_chart.*, tab1_monitor.*, tab2_replay.*, tab3_controller.*
│   ├── scripts/
│   └── traces/
├── xv6_kernel/
│   ├── kernel/           # Modified xv6-riscv kernel (stats, settrace, priority)
│   └── user/             # test_m1_stats.c, test_m2_trace.c, test_m3_prio.c
├── graphs/               # Experiment screenshots & verification images
├── report/               # Final Report PDF
└── README.md
```

## Prerequisites (Ubuntu)
```bash
sudo apt update
sudo apt install -y build-essential cmake g++ qtbase5-dev gcc-riscv64-linux-gnu qemu-system-misc
```

## Build & Run — Part 1: Linux Qt5 Application (`linux_app`)
```bash
cd linux_app
mkdir -p build
cd build
cmake ..
make -j$(nproc)
./g5_app
```
This builds four executables:
- `g5_app` — Integrated Qt5 desktop application (Top Bar + Tab 1 + Tab 2 + Tab 3)
- `proc_reader` — M1 helper reading `/proc` (CPU%, RAM%, top 30 processes sorted by RAM)
- `workload_job` — M2 helper spawned inside a shared Process Group (`PGID`)
- `renice_helper` — M3 helper for priority (`nice`) adjustments

To cleanly shut down any lingering background processes before a fresh run:
```bash
pkill -f g5_app; pkill -f proc_reader; pkill -f workload_job; rm -f /tmp/g5_m2_m3.fifo
```

## Build & Run — Part 2: `xv6_kernel` (QEMU RISC-V)
```bash
cd xv6_kernel
make qemu
```
Inside the xv6 shell prompt (`$ `), run each member's test program:
```sh
test_m1_stats
test_m2_trace
test_m3_prio
```
Expected outputs:
- `test_m1_stats`: prints `PID`, `Name`, `CPU Ticks`, and `Context Switches`.
- `test_m2_trace`: traces parent and child system calls (`fork`, `getpid`) via `settrace`.
- `test_m3_prio`: high-priority child (`prio=1`) finishes before low-priority child (`prio=25`).

To exit QEMU: press `Ctrl + A`, release, then press `X`.

## Key Features & IPC Flow
- **FIFO Pipeline:** `M1 -> FIFO 1 (STAT | OVERLOAD) -> M2 -> FIFO 2 (JOB | JOB_DONE | FREEZE_REQ) -> M3` (plus `FIFO 3` M3 → M1 feedback channel).
- **Auto-Freeze (Group Throttling):** When `Auto-Freeze` is enabled and total CPU exceeds the `CPU Limit` slider while a replay workload is active (`PGID > 0`), M3 freezes only the replayed process group via `killpg(SIGSTOP)` without affecting Ubuntu user applications.
- **Signal Handling (`SignalBus`):** Self-pipe pattern with `QSocketNotifier` handles `SIGALRM`, `SIGUSR1` (toggle recording), `SIGCHLD` (zombie-free reaping via `waitpid`), and `SIGINT` (clean shutdown).
- **Broken Pipe Resilience:** `SIGPIPE` is set to `SIG_IGN`, and `EPIPE`/`ENXIO`/`EBADF` are caught safely when testing `Test: Close FIFO2 Reader`.
- **Threads & Stack Sizes:** M2 recorder/replayer threads use 2 MB stack (`pthread_attr_setstacksize`); M3 detached watchdog thread uses 4 MB stack.
- **Deadlock Avoidance & Detection:** Tab 3 validates `request <= (max_need - alloc)` before running Banker's Algorithm safety check and Wait-For Graph cycle detection.

