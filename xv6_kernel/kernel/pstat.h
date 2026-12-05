#ifndef PSTAT_H
#define PSTAT_H

struct pstat {
  int pid;
  int state;
  uint64 cpu_ticks;
  uint64 ctx_switches;
  char name[16];
};

#endif
