//FEX tells programs the wrong location of their own file if they were started through a relative link, like /usr/bin/firefox-esr -> ../lib/firefox-esr/firefox-esr
//so tell FEX the real location. vdesktop compiles this when it downloads FEX, and the kernel starts it like this: FEX <location> <name> <arguments>
#define _GNU_SOURCE
#include <dlfcn.h>
#include <fcntl.h>
#include <stdlib.h>
#include <string.h>
#include <sys/auxv.h>
#include <sys/resource.h>
#include <sys/socket.h>
#include <unistd.h>

//in a sandbox with a seccomp filter (flatpak), FEX starts programs by itself: FEX <location> <arguments>. It cannot do that with scripts, so let the kernel start those
__attribute__((constructor)) static void start_script(int argc, char **argv) {
  char start[2];
  if (argc < 2 || getauxval(AT_EXECFD) != 0)
    return;
  int fd = open(argv[1], O_RDONLY | O_CLOEXEC);
  if (fd < 0)
    return;
  ssize_t length = read(fd, start, 2);
  close(fd);
  if (length == 2 && start[0] == '#' && start[1] == '!') {
    unsetenv("FEX_EXECVEFD"); //was meant for this process, the next one would look for its program there
    execv(argv[1], argv + 1);
  }
}

__attribute__((constructor)) static void resolve_link(int argc, char **argv) {
  char *path;
  if (argc > 2 && getauxval(AT_EXECFD) != 0 && argv[1][0] == '/' && (path = realpath(argv[1], NULL)))
    argv[1] = path;
}

//FEX keeps a connection to its server open, and that gets the number of a file that programs expect to be free: 3. Give it a high number instead
//it is the first one that FEX opens, before the program starts. All others belong to the program
int socket(int domain, int type, int protocol) {
  static int (*real)(int, int, int), moved;
  if (!real)
    real = dlsym(RTLD_NEXT, "socket");
  int fd = real(domain, type, protocol);
  if (fd < 0 || domain != AF_UNIX || __atomic_exchange_n(&moved, 1, __ATOMIC_RELAXED))
    return fd;
  struct rlimit limit;
  int high = getrlimit(RLIMIT_NOFILE, &limit) == 0 && limit.rlim_cur < 1024 ? limit.rlim_cur - 8 : 1000;
  int new = fcntl(fd, F_DUPFD_CLOEXEC, high);
  if (new < 0)
    return fd;
  close(fd);
  return new;
}

//FEX looks for its rules in the list of the kernel. The guest has that list in another place, and sandboxes like flatpak do not have it at all
//without the rules, scripts start other programs without the kernel: sudo has no rights then, and in a sandbox nothing starts. The rules are always there, or FEX would not run
int access(const char *path, int mode) {
  static int (*real)(const char *, int);
  if (strncmp(path, "/proc/sys/fs/binfmt_misc/FEX-x86", 32) == 0)
    return 0;
  if (!real)
    real = dlsym(RTLD_NEXT, "access");
  return real(path, mode);
}
