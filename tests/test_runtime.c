/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "logbuf.h"
#include "runtime.h"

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

static OCRuntimeSnapshot wait_terminal(void)
{
  OCRuntimeSnapshot snapshot;
  for (int i = 0; i < 1000; i++) {
    oc_runtime_snapshot(&snapshot);
    if (snapshot.phase != OC_RUNTIME_RUNNING) {
      return snapshot;
    }
    struct timespec delay = {0, 10000000};
    nanosleep(&delay, NULL);
  }
  memset(&snapshot, 0, sizeof(snapshot));
  snapshot.phase = OC_RUNTIME_FAILED;
  snprintf(snapshot.detail, sizeof(snapshot.detail), "test timed out");
  return snapshot;
}

static int make_fixture(char *root, size_t size)
{
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !*tmp) {
    tmp = "/tmp";
  }
  snprintf(root, size, "%s/oc-runtime-XXXXXX", tmp);
  return mkdtemp(root) != NULL;
}

int main(void)
{
  CHECK(strcmp(oc_runtime_channel_name(OC_CHANNEL_STABLE), "stable") == 0);
  CHECK(strcmp(oc_runtime_channel_name(OC_CHANNEL_BETA), "beta") == 0);
  CHECK(strcmp(oc_runtime_channel_name(OC_CHANNEL_DEV), "dev") == 0);
  CHECK(strcmp(oc_runtime_channel_version(OC_CHANNEL_STABLE), "latest") == 0);
  CHECK(strcmp(oc_runtime_channel_version(OC_CHANNEL_BETA), "beta") == 0);
  CHECK(strcmp(oc_runtime_channel_version(OC_CHANNEL_DEV), "main") == 0);

  char root[256];
  char cli[300];
  char args[300];
  char allow[300];
  char installer[300];
  char install_args[300];
  CHECK(make_fixture(root, sizeof(root)));
  snprintf(cli, sizeof(cli), "%s/openclaw", root);
  snprintf(args, sizeof(args), "%s/args", root);
  snprintf(allow, sizeof(allow), "%s/allow", root);
  snprintf(installer, sizeof(installer), "%s/installer", root);
  snprintf(install_args, sizeof(install_args), "%s/install-args", root);
  CHECK(setenv("HOME", root, 1) == 0);
  CHECK(setenv("OPENCLAW_NATIVE_CLI", cli, 1) == 0);
  CHECK(setenv("OC_TEST_ARGS", args, 1) == 0);
  CHECK(setenv("OC_TEST_ALLOW", allow, 1) == 0);
  CHECK(setenv("OC_TEST_INSTALL_ARGS", install_args, 1) == 0);

  const char *fake_cli =
      "#!" OC_TEST_SHELL "\n"
      "if [ \"$1\" = \"--version\" ]; then echo 'OpenClaw 9.8.7'; exit 0; fi\n"
      "printf '%s\\n' \"$@\" > \"$OC_TEST_ARGS\"\n"
      "if [ \"$1\" = \"update\" ] && [ \"$2\" = \"repair\" ]; then "
      "echo 'repair complete'; exit 0; fi\n"
      "if [ \"$1\" = \"update\" ]; then\n"
      "  if [ ! -f \"$OC_TEST_ALLOW\" ]; then echo 'network down' >&2; exit 9; fi\n"
      "  if [ -n \"$OC_TEST_BLOCK\" ]; then sleep 1; fi\n"
      "  echo 'update complete'; exit 0\n"
      "fi\n"
      "exit 2\n";
  CHECK(write_text(cli, fake_cli, 1));

  oc_runtime_init();
  CHECK(oc_runtime_start(OC_RUNTIME_DETECT, OC_CHANNEL_STABLE) == 0);
  OCRuntimeSnapshot snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_SUCCESS);
  CHECK(snapshot.cli_available == 1);
  CHECK(strstr(oc_log_text(), "OpenClaw 9.8.7") != NULL);

  CHECK(oc_runtime_start(OC_RUNTIME_INSTALL, OC_CHANNEL_BETA) == 0);
  snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_SUCCESS);
  CHECK(snapshot.exit_code == 0);
  char output[2048];
  CHECK(read_text(args, output, sizeof(output)));
  CHECK(strstr(output, "update\nrepair\n--channel\nbeta\n--yes\n--no-restart\n") != NULL);
  CHECK(strstr(oc_log_text(), "repair complete") != NULL);

  CHECK(oc_runtime_start(OC_RUNTIME_UPDATE, OC_CHANNEL_STABLE) == 0);
  snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_FAILED);
  CHECK(snapshot.exit_code == 9);
  CHECK(strstr(oc_log_text(), "network down") != NULL);

  CHECK(write_text(allow, "yes\n", 0));
  CHECK(setenv("OC_TEST_BLOCK", "1", 1) == 0);
  CHECK(oc_runtime_start(OC_RUNTIME_UPDATE, OC_CHANNEL_DEV) == 0);
  CHECK(oc_runtime_start(OC_RUNTIME_UPDATE, OC_CHANNEL_DEV) == -1);
  snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_SUCCESS);
  CHECK(strstr(output, "update") != NULL);
  CHECK(read_text(args, output, sizeof(output)));
  CHECK(strstr(output, "update\n--channel\ndev\n--yes\n--no-restart\n") != NULL);
  CHECK(unsetenv("OC_TEST_BLOCK") == 0);
  oc_runtime_shutdown();

  const char *fake_installer =
      "#!" OC_TEST_SHELL "\n"
      "printf '%s\\n' \"$@\" > \"$OC_TEST_INSTALL_ARGS\"\n"
      "cat > \"$OPENCLAW_NATIVE_CLI\" <<'EOF'\n"
      "#!" OC_TEST_SHELL "\n"
      "if [ \"$1\" = \"--version\" ]; then echo 'OpenClaw 10.0.0'; exit 0; fi\n"
      "exit 0\n"
      "EOF\n"
      "chmod +x \"$OPENCLAW_NATIVE_CLI\"\n"
      "echo 'install complete'\n";
  CHECK(unlink(cli) == 0);
  CHECK(write_text(installer, fake_installer, 1));
  CHECK(setenv("OPENCLAW_NATIVE_INSTALLER", installer, 1) == 0);
  oc_runtime_init();
  CHECK(oc_runtime_start(OC_RUNTIME_INSTALL, OC_CHANNEL_DEV) == 0);
  snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_SUCCESS);
  CHECK(snapshot.cli_available == 1);
  CHECK(read_text(install_args, output, sizeof(output)));
  CHECK(strstr(output, "--version\nmain\n") != NULL);
  CHECK(strstr(output, "--install-method\ngit\n") != NULL);
  CHECK(strstr(oc_log_text(), "OpenClaw 10.0.0") != NULL);
  oc_runtime_shutdown();

  CHECK(unlink(cli) == 0);
  CHECK(write_text(installer, "#!/bin/sh\necho 'claimed success'\nexit 0\n", 1));
  oc_runtime_init();
  CHECK(oc_runtime_start(OC_RUNTIME_INSTALL, OC_CHANNEL_STABLE) == 0);
  snapshot = wait_terminal();
  CHECK(snapshot.phase == OC_RUNTIME_FAILED);
  CHECK(snapshot.cli_available == 0);
  CHECK(strstr(snapshot.detail, "仍不可用") != NULL);
  oc_runtime_shutdown();

  CHECK(unsetenv("OPENCLAW_NATIVE_CLI") == 0);
  CHECK(unsetenv("OPENCLAW_NATIVE_INSTALLER") == 0);
  CHECK(unsetenv("OC_TEST_ARGS") == 0);
  CHECK(unsetenv("OC_TEST_ALLOW") == 0);
  CHECK(unsetenv("OC_TEST_INSTALL_ARGS") == 0);
  puts("runtime: all tests passed");
  return 0;
}
