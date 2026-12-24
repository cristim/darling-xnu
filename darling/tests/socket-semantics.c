// CFLAGS:
// Sockets where Linux differs from Darwin, and SIGINFO. The values are those of macOS 15.
#include <errno.h>
#include <fcntl.h>
#include <netinet/in.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/socket.h>
#include <sys/ucred.h>
#include <sys/un.h>
#include <sys/wait.h>
#include <unistd.h>

static int failures, checks;
#define CHECK(x)                                                               \
  do {                                                                         \
    checks++;                                                                  \
    errno = 0;                                                                 \
    if (!(x)) {                                                                \
      printf("FAIL line %d: %s (errno %d)\n", __LINE__, #x, errno);            \
      failures++;                                                              \
    }                                                                          \
  } while (0)
#define FAILS(call, error) CHECK((call) == -1 && errno == (error))

static struct sockaddr_in loopback(int fd) {
  struct sockaddr_in address = {.sin_len = sizeof(address), .sin_family = AF_INET};
  socklen_t size = sizeof(address);
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  CHECK(bind(fd, (struct sockaddr *)&address, size) == 0);
  CHECK(getsockname(fd, (struct sockaddr *)&address, &size) == 0);
  return address;
}

static void tcp_pair(int fds[2]) {
  int listener = socket(AF_INET, SOCK_STREAM, 0);
  struct sockaddr_in address = loopback(listener);
  CHECK(listen(listener, 1) == 0);
  fds[0] = socket(AF_INET, SOCK_STREAM, 0);
  CHECK(connect(fds[0], (struct sockaddr *)&address, sizeof(address)) == 0);
  fds[1] = accept(listener, NULL, NULL);
  close(listener);
}

static void peer_credentials(void) {
  int fds[2], plain = socket(AF_UNIX, SOCK_STREAM, 0), pid = 0;
  struct xucred cred;
  socklen_t size = sizeof(cred);
  uid_t uid = 12345;
  gid_t gid = 12345;

  memset(&cred, 0xff, sizeof(cred));
  CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
  CHECK(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEERCRED, &cred, &size) == 0);
  CHECK(size == sizeof(cred) && cred.cr_version == XUCRED_VERSION);
  CHECK(cred.cr_uid == geteuid() && cred.cr_ngroups > 0 && cred.cr_groups[0] == getegid());
  CHECK(getpeereid(fds[0], &uid, &gid) == 0 && uid == geteuid() && gid == getegid());
  size = 8;
  CHECK(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEERCRED, &cred, &size) == 0 && size == 8);
  char wide[16];
  size = sizeof(wide);
  CHECK(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEERPID, wide, &size) == 0 && size == sizeof(pid));
  memcpy(&pid, wide, sizeof(pid));
  CHECK(pid == getpid());
  pid = 0;
  size = sizeof(pid);
  CHECK(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEEREPID, &pid, &size) == 0 && pid == getpid());
  close(fds[0]);
  close(fds[1]);

  size = sizeof(cred);
  FAILS(getsockopt(plain, SOL_LOCAL, LOCAL_PEERCRED, &cred, &size), ENOTCONN);
  size = sizeof(pid);
  FAILS(getsockopt(plain, SOL_LOCAL, LOCAL_PEERPID, &pid, &size), ENOTCONN);

  CHECK(socketpair(AF_UNIX, SOCK_DGRAM, 0, fds) == 0);
  size = sizeof(cred);
  FAILS(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEERCRED, &cred, &size), EINVAL);
  size = sizeof(pid);
  CHECK(getsockopt(fds[0], SOL_LOCAL, LOCAL_PEERPID, &pid, &size) == 0 && pid == getpid());

  // The server sees the client's process, and a listening socket has no peer.
  struct sockaddr_un name = {.sun_family = AF_UNIX};
  snprintf(name.sun_path, sizeof(name.sun_path), "/tmp/socket-semantics.%d", getpid());
  name.sun_len = SUN_LEN(&name);
  int listener = socket(AF_UNIX, SOCK_STREAM, 0);
  CHECK(bind(listener, (struct sockaddr *)&name, sizeof(name)) == 0 && listen(listener, 1) == 0);
  size = sizeof(cred);
  FAILS(getsockopt(listener, SOL_LOCAL, LOCAL_PEERCRED, &cred, &size), ENOTCONN);
  fflush(stdout);
  pid_t child = fork();
  if (child == 0) {
    char byte;
    int client = socket(AF_UNIX, SOCK_STREAM, 0);
    if (connect(client, (struct sockaddr *)&name, sizeof(name)) != 0)
      _exit(1);
    read(client, &byte, 1);
    _exit(0);
  }
  int server = accept(listener, NULL, NULL);
  size = sizeof(pid);
  CHECK(getsockopt(server, SOL_LOCAL, LOCAL_PEERPID, &pid, &size) == 0 && pid == child);
  CHECK(getpeereid(server, &uid, &gid) == 0 && uid == geteuid());
  close(server);
  waitpid(child, NULL, 0);
  unlink(name.sun_path);

  // The same numbers are IP options on another socket: no credentials there.
  int udp = socket(AF_INET, SOCK_DGRAM, 0);
  memset(&cred, 0x55, sizeof(cred));
  size = sizeof(cred);
  CHECK(getsockopt(udp, IPPROTO_IP, IP_OPTIONS, &cred, &size) == 0 && size == 0 && cred.cr_uid == 0x55555555);
  FAILS(getpeereid(udp, &uid, &gid), EINVAL);
}

static void connected_datagram(void) {
  int fd = socket(AF_INET, SOCK_DGRAM, 0), peer = socket(AF_INET, SOCK_DGRAM, 0), other = socket(AF_INET, SOCK_DGRAM, 0);
  struct sockaddr_in to = loopback(peer), elsewhere = loopback(other);
  struct iovec iov = {"x", 1};
  struct msghdr message = {.msg_name = &elsewhere, .msg_namelen = sizeof(elsewhere), .msg_iov = &iov, .msg_iovlen = 1};

  CHECK(sendto(fd, "x", 1, 0, (struct sockaddr *)&elsewhere, sizeof(elsewhere)) == 1);
  CHECK(sendmsg(fd, &message, 0) == 1);
  CHECK(connect(fd, (struct sockaddr *)&to, sizeof(to)) == 0);
  FAILS(sendto(fd, "x", 1, 0, (struct sockaddr *)&elsewhere, sizeof(elsewhere)), EISCONN);
  FAILS(sendto(fd, "x", 1, 0, (struct sockaddr *)&to, sizeof(to)), EISCONN);
  FAILS(sendmsg(fd, &message, 0), EISCONN);
  FAILS(sendto(fd, "x", 1, 0, (struct sockaddr *)&to, 0), EINVAL);
  CHECK(send(fd, "x", 1, 0) == 1);
  CHECK(sendto(fd, "x", 1, 0, NULL, 0) == 1);

  int stream[2];
  tcp_pair(stream);
  CHECK(sendto(stream[0], "x", 1, 0, (struct sockaddr *)&to, sizeof(to)) == 1);
}

static void shut_down_reading(int fds[2], int how, int fill) {
  char data[6000] = "", buffer[16]; // less than a local socket holds
  int queued = -1;
  CHECK(write(fds[1], data, sizeof(data)) == sizeof(data));
  fcntl(fds[1], F_SETFL, O_NONBLOCK); // Darwin ignores MSG_DONTWAIT when sending
  while (fill && write(fds[1], data, sizeof(data)) > 0)
    ;
  CHECK(recv(fds[0], buffer, sizeof(buffer), MSG_PEEK) == sizeof(buffer));
  usleep(50000);
  CHECK(shutdown(fds[0], how) == 0);
  CHECK(ioctl(fds[0], FIONREAD, &queued) == 0 && queued == 0);
  CHECK(read(fds[0], buffer, sizeof(buffer)) == 0);
  close(fds[0]);
  close(fds[1]);
}

static volatile sig_atomic_t caught;
static void handler(int signum) { caught = signum; }

int main(void) {
  int fds[2];
  char buffer[16];

  setvbuf(stdout, NULL, _IONBF, 0);
  peer_credentials();
  connected_datagram();

  int hows[] = {SHUT_RD, SHUT_RDWR};
  for (int i = 0; i < 2; i++) {
    CHECK(socketpair(AF_UNIX, SOCK_STREAM, 0, fds) == 0);
    shut_down_reading(fds, hows[i], 1);
    tcp_pair(fds);
    shut_down_reading(fds, hows[i], 0);
  }
  // Closing the write side keeps what the peer sent.
  tcp_pair(fds);
  CHECK(write(fds[1], "hello", 5) == 5);
  CHECK(shutdown(fds[0], SHUT_WR) == 0);
  CHECK(read(fds[0], buffer, sizeof(buffer)) == 5);

  kill(getpid(), SIGINFO); // ignored by default
  signal(SIGINFO, handler);
  kill(getpid(), SIGINFO);
  CHECK(caught == SIGINFO);

  printf("%d of %d checks failed\n", failures, checks);
  return failures != 0;
}
