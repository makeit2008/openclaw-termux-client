/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "logbuf.h"
#include "ssh.h"

#ifdef __ANDROID__
#define OC_TEST_SHELL "/system/bin/sh"
#else
#define OC_TEST_SHELL "/bin/sh"
#endif

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

static int write_text(const char *path, const char *text, int executable)
{
  FILE *file = fopen(path, "w");
  if (!file) {
    return 0;
  }
  int ok = fputs(text, file) >= 0 && fclose(file) == 0;
  return ok && (!executable || chmod(path, 0755) == 0);
}

static int read_text(const char *path, char *out, size_t size)
{
  FILE *file = fopen(path, "r");
  if (!file) {
    return 0;
  }
  size_t used = fread(out, 1, size - 1, file);
  out[used] = '\0';
  int ok = !ferror(file);
  fclose(file);
  return ok;
}

static void delay_ms(void)
{
  struct timespec delay = {0, 10000000};
  nanosleep(&delay, NULL);
}

static OCSSHSnapshot wait_active(const char *count_path, const char *args_path, int attempts)
{
  OCSSHSnapshot snapshot;
  for (int i = 0; i < 1000; i++) {
    oc_ssh_snapshot(&snapshot);
    char count[32];
    char args[4096];
    if (snapshot.active && read_text(count_path, count, sizeof(count)) &&
        atoi(count) >= attempts && read_text(args_path, args, sizeof(args)) &&
        strstr(args, "-N\n-L\n") && strstr(args, "--\noperator@example.com\n")) {
      return snapshot;
    }
    if (!snapshot.active && snapshot.phase == OC_SSH_FAILED) {
      return snapshot;
    }
    delay_ms();
  }
  memset(&snapshot, 0, sizeof(snapshot));
  snapshot.phase = OC_SSH_FAILED;
  return snapshot;
}

static OCSSHSnapshot wait_finished(void)
{
  OCSSHSnapshot snapshot;
  for (int i = 0; i < 1000; i++) {
    oc_ssh_snapshot(&snapshot);
    if (!snapshot.active) {
      return snapshot;
    }
    delay_ms();
  }
  memset(&snapshot, 0, sizeof(snapshot));
  snapshot.phase = OC_SSH_FAILED;
  return snapshot;
}

int main(void)
{
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !*tmp) {
    tmp = "/tmp";
  }
  char root[256];
  snprintf(root, sizeof(root), "%s/oc-ssh-XXXXXX", tmp);
  CHECK(mkdtemp(root) != NULL);
  char executable[300];
  char count[300];
  char args[300];
  snprintf(executable, sizeof(executable), "%s/ssh", root);
  snprintf(count, sizeof(count), "%s/count", root);
  snprintf(args, sizeof(args), "%s/args", root);
  CHECK(setenv("OPENCLAW_NATIVE_SSH", executable, 1) == 0);
  CHECK(setenv("OC_TEST_SSH_COUNT", count, 1) == 0);
  CHECK(setenv("OC_TEST_SSH_ARGS", args, 1) == 0);

  const char *fake_ssh =
      "#!" OC_TEST_SHELL "\n"
      "n=0; if [ -f \"$OC_TEST_SSH_COUNT\" ]; then n=$(cat \"$OC_TEST_SSH_COUNT\"); fi\n"
      "n=$((n+1)); printf '%s\\n' \"$n\" > \"$OC_TEST_SSH_COUNT\"\n"
      "printf '%s\\n' \"$@\" > \"$OC_TEST_SSH_ARGS\"\n"
      "if [ \"$OC_TEST_SSH_MODE\" = always ]; then echo 'Connection refused' >&2; exit 255; fi\n"
      "if [ \"$OC_TEST_SSH_MODE\" = permanent ]; then "
      "echo 'Permission denied (publickey).' >&2; exit 255; fi\n"
      "if [ \"$OC_TEST_SSH_MODE\" = once ] && [ \"$n\" = 1 ]; then "
      "echo 'Connection reset by peer' >&2; exit 255; fi\n"
      "echo 'tunnel-started'\n"
      "while :; do sleep 30; done\n";
  CHECK(write_text(executable, fake_ssh, 1));

  oc_ssh_init();
  CHECK(setenv("OC_TEST_SSH_MODE", "once", 1) == 0);
  CHECK(oc_ssh_start("operator@example.com:2222", 18789) == 0);
  OCSSHSnapshot snapshot = wait_active(count, args, 2);
  CHECK(snapshot.active);
  CHECK(snapshot.phase == OC_SSH_ACTIVE);
  CHECK(snapshot.attempt == 2);
  CHECK(snapshot.local_port > 0 && snapshot.local_port <= 65535);
  char output[4096];
  char expected[600];
  CHECK(read_text(args, output, sizeof(output)));
  CHECK(strstr(output, "-N\n-L\n") != NULL);
  snprintf(expected, sizeof(expected), "127.0.0.1:%d:127.0.0.1:18789", snapshot.local_port);
  CHECK(strstr(output, expected) != NULL);
  CHECK(strstr(output, "-p\n2222\n") != NULL);
  CHECK(strstr(output, "BatchMode=yes") != NULL);
  CHECK(strstr(output, "StrictHostKeyChecking=yes") != NULL);
  CHECK(strstr(output, "ExitOnForwardFailure=yes") != NULL);
  CHECK(strstr(output, "--\noperator@example.com\n") != NULL);
  CHECK(strstr(oc_log_text(), "重试") != NULL);
  oc_ssh_stop();
  snapshot = wait_finished();
  CHECK(!snapshot.active);
  CHECK(snapshot.phase == OC_SSH_IDLE);

  CHECK(write_text(count, "0\n", 0));
  CHECK(setenv("OC_TEST_SSH_MODE", "permanent", 1) == 0);
  CHECK(oc_ssh_start("operator@example.com", 18789) == 0);
  snapshot = wait_finished();
  CHECK(snapshot.phase == OC_SSH_FAILED);
  CHECK(snapshot.attempt == 1);
  CHECK(read_text(count, output, sizeof(output)));
  CHECK(atoi(output) == 1);
  CHECK(strstr(snapshot.detail, "失败") != NULL);
  oc_ssh_stop();

  CHECK(write_text(count, "0\n", 0));
  CHECK(setenv("OC_TEST_SSH_MODE", "always", 1) == 0);
  CHECK(oc_ssh_start("operator@example.com", 18789) == 0);
  snapshot = wait_finished();
  CHECK(snapshot.phase == OC_SSH_FAILED);
  CHECK(snapshot.attempt == 3);
  CHECK(read_text(count, output, sizeof(output)));
  CHECK(atoi(output) == 3);
  oc_ssh_stop();

  CHECK(unsetenv("OPENCLAW_NATIVE_SSH") == 0);
  CHECK(unsetenv("OC_TEST_SSH_COUNT") == 0);
  CHECK(unsetenv("OC_TEST_SSH_ARGS") == 0);
  CHECK(unsetenv("OC_TEST_SSH_MODE") == 0);
  puts("ssh tunnel: all tests passed");
  return 0;
}
