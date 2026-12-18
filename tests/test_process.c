/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#include "process.h"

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

typedef struct {
  char text[200000];
  size_t used;
  int lines;
  int cancel;
} Capture;

static void capture_line(void *userdata, const char *stream, const char *line)
{
  Capture *capture = userdata;
  int wrote = snprintf(capture->text + capture->used,
                       sizeof(capture->text) - capture->used,
                       "%s:%s\n", stream, line);
  if (wrote > 0 && (size_t)wrote < sizeof(capture->text) - capture->used) {
    capture->used += (size_t)wrote;
  }
  else {
    capture->used = sizeof(capture->text) - 1;
  }
  capture->lines++;
  if (strstr(line, "started")) {
    capture->cancel = 1;
  }
}

static int should_cancel(void *userdata)
{
  return ((Capture *)userdata)->cancel;
}

int main(void)
{
  Capture capture = {0};
  char *basic[] = {OC_TEST_SHELL, "-c",
                   "printf 'first\\n'; printf 'problem\\n' >&2; printf 'last'", NULL};
  CHECK(oc_process_run(basic, capture_line, NULL, &capture) == 0);
  CHECK(strstr(capture.text, "stdout:first\n") != NULL);
  CHECK(strstr(capture.text, "stderr:problem\n") != NULL);
  CHECK(strstr(capture.text, "stdout:last\n") != NULL);
  CHECK(capture.lines == 3);

  memset(&capture, 0, sizeof(capture));
  char *busy[] = {OC_TEST_SHELL, "-c",
                  "i=0; while [ \"$i\" -lt 900 ]; do "
                  "echo 'stdout-abcdefghijklmnopqrstuvwxyz-abcdefghijklmnopqrstuvwxyz-0123456789'; "
                  "echo 'stderr-abcdefghijklmnopqrstuvwxyz-abcdefghijklmnopqrstuvwxyz-0123456789' >&2; "
                  "i=$((i+1)); done; exit 7", NULL};
  CHECK(oc_process_run(busy, capture_line, NULL, &capture) == 7);
  CHECK(capture.lines == 1800);
  CHECK(strstr(capture.text, "stdout-abcdef") != NULL);
  CHECK(strstr(capture.text, "stderr-abcdef") != NULL);

  memset(&capture, 0, sizeof(capture));
  char *missing[] = {"/definitely/missing/openclaw-native-test", NULL};
  CHECK(oc_process_run(missing, capture_line, NULL, &capture) == 127);
  CHECK(strstr(capture.text, "stderr:") != NULL);

  memset(&capture, 0, sizeof(capture));
  char *blocking[] = {OC_TEST_SHELL, "-c", "echo started; sleep 30", NULL};
  struct timespec before, after;
  CHECK(clock_gettime(CLOCK_MONOTONIC, &before) == 0);
  CHECK(oc_process_run(blocking, capture_line, should_cancel, &capture) == 128 + SIGTERM);
  CHECK(clock_gettime(CLOCK_MONOTONIC, &after) == 0);
  double elapsed = (double)(after.tv_sec - before.tv_sec) +
                   (double)(after.tv_nsec - before.tv_nsec) / 1000000000.0;
  CHECK(elapsed < 5.0);

  puts("process: all tests passed");
  return 0;
}
