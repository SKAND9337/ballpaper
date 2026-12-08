// Internal exec trampoline: supervised media helpers cannot outlive a crashed owner.
#include <cerrno>
#include <csignal>
#include <cstdlib>
#include <sys/prctl.h>
#include <unistd.h>
int main(int argc, char** argv) {
  if (argc < 3) return 2;
  char* end = nullptr;
  const long owner = std::strtol(argv[1], &end, 10);
  if (!end || *end || owner <= 1) return 2;
  if (prctl(PR_SET_PDEATHSIG, SIGKILL) != 0 || getppid() != owner) return 1;
  execvp(argv[2], argv + 2);
  return errno == ENOENT ? 127 : 126;
}
