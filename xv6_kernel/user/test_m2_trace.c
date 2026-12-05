#include "kernel/types.h"
#include "kernel/syscall.h"
#include "user/user.h"

int
main(void)
{
  settrace((1 << SYS_fork) | (1 << SYS_getpid));

  int pid = fork();

  if(pid == 0) {
    printf("Child PID: %d\n", getpid());
    exit(0);
  }

  wait(0);
  printf("Parent PID: %d\n", getpid());

  exit(0);
}
