/* 双管道非阻塞读取，避免 stderr 写满后子进程与父进程互相等待。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "process.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/types.h>
#include <sys/wait.h>
#include <unistd.h>

#define OC_PROCESS_LINE_MAX 512

typedef struct {
  int fd;
  const char *name;
  char line[OC_PROCESS_LINE_MAX];
  size_t used;
} OCProcessStream;

static void emit_line(OCProcessStream *stream, OCProcessLineFn on_line, void *userdata,
                      int allow_empty)
{
  if (!stream->used && !allow_empty) {
    return;
  }
  stream->line[stream->used] = '\0';
  if (on_line) {
    on_line(userdata, stream->name, stream->line);
  }
  stream->used = 0;
}

static void close_stream(OCProcessStream *stream, OCProcessLineFn on_line, void *userdata)
{
  if (stream->fd < 0) {
    return;
  }
  close(stream->fd);
  stream->fd = -1;
  emit_line(stream, on_line, userdata, 0);
}

static void read_stream(OCProcessStream *stream, OCProcessLineFn on_line, void *userdata)
{
  char buffer[256];
  for (;;) {
    ssize_t count = read(stream->fd, buffer, sizeof(buffer));
    if (count > 0) {
      for (ssize_t i = 0; i < count; i++) {
        const char c = buffer[i];
        if (c == '\r') {
          continue;
        }
        if (c == '\n') {
          emit_line(stream, on_line, userdata, 1);
          continue;
        }
        if (stream->used + 1 >= sizeof(stream->line)) {
          emit_line(stream, on_line, userdata, 0);
        }
        stream->line[stream->used++] = c;
      }
      continue;
    }
    if (count == 0) {
      close_stream(stream, on_line, userdata);
      return;
    }
    if (errno == EINTR) {
      continue;
    }
    if (errno == EAGAIN || errno == EWOULDBLOCK) {
      return;
    }
    close_stream(stream, on_line, userdata);
    return;
  }
}

static int nonblocking(int fd)
{
  int flags = fcntl(fd, F_GETFL, 0);
  return flags >= 0 && fcntl(fd, F_SETFL, flags | O_NONBLOCK) == 0;
}

static void close_pair(int pair[2])
{
  close(pair[0]);
  close(pair[1]);
}

int oc_process_run(char *const argv[], OCProcessLineFn on_line,
                   OCProcessCancelFn should_cancel, void *userdata)
{
  int output[2];
  int errors[2];
  if (pipe(output) != 0) {
    return -1;
  }
  if (pipe(errors) != 0) {
    close_pair(output);
    return -1;
  }

  pid_t pid = fork();
  if (pid == 0) {
    setpgid(0, 0);
    int nullfd = open("/dev/null", O_RDONLY);
    if (nullfd >= 0) {
      dup2(nullfd, STDIN_FILENO);
    }
    dup2(output[1], STDOUT_FILENO);
    dup2(errors[1], STDERR_FILENO);
    if (nullfd > STDERR_FILENO) {
      close(nullfd);
    }
    close_pair(output);
    close_pair(errors);
    execvp(argv[0], argv);
    static const char message[] = "could not start process\n";
    ssize_t ignored = write(STDERR_FILENO, message, sizeof(message) - 1);
    (void)ignored;
    _exit(127);
  }
  if (pid < 0) {
    close_pair(output);
    close_pair(errors);
    return -1;
  }

  setpgid(pid, pid);
  close(output[1]);
  close(errors[1]);
  OCProcessStream streams[2] = {
      {output[0], "stdout", {0}, 0},
      {errors[0], "stderr", {0}, 0},
  };
  if (!nonblocking(streams[0].fd) || !nonblocking(streams[1].fd)) {
    kill(-pid, SIGTERM);
    kill(pid, SIGTERM);
    close_stream(&streams[0], on_line, userdata);
    close_stream(&streams[1], on_line, userdata);
    while (waitpid(pid, NULL, 0) < 0 && errno == EINTR) {
    }
    return -1;
  }

  int cancelled = 0;
  int cancel_ticks = 0;
  while (streams[0].fd >= 0 || streams[1].fd >= 0) {
    if (!cancelled && should_cancel && should_cancel(userdata)) {
      cancelled = 1;
    }
    if (cancelled) {
      /* The first SIGTERM can precede a shell spawning its next command. Keep
       * covering the group until every writer closes, then escalate. */
      int signal = cancel_ticks >= 5 ? SIGKILL : SIGTERM;
      kill(-pid, signal);
      kill(pid, signal);
      cancel_ticks++;
    }

    struct pollfd fds[2];
    nfds_t count = 0;
    for (int i = 0; i < 2; i++) {
      if (streams[i].fd >= 0) {
        fds[count].fd = streams[i].fd;
        fds[count].events = POLLIN;
        fds[count].revents = 0;
        count++;
      }
    }
    int ready = poll(fds, count, 100);
    if (ready < 0) {
      if (errno == EINTR) {
        continue;
      }
      close_stream(&streams[0], on_line, userdata);
      close_stream(&streams[1], on_line, userdata);
      break;
    }
    for (nfds_t i = 0; i < count; i++) {
      if (fds[i].revents & (POLLIN | POLLHUP | POLLERR | POLLNVAL)) {
        int index = fds[i].fd == streams[0].fd ? 0 : 1;
        read_stream(&streams[index], on_line, userdata);
      }
    }
  }

  int status;
  while (waitpid(pid, &status, 0) < 0) {
    if (errno != EINTR) {
      return -1;
    }
  }
  if (WIFEXITED(status)) {
    return WEXITSTATUS(status);
  }
  if (WIFSIGNALED(status)) {
    return 128 + WTERMSIG(status);
  }
  return -1;
}
