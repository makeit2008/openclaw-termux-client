/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "window_state.h"

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

static int write_text(const char *path, const char *text)
{
  FILE *file = fopen(path, "w");
  if (!file) {
    return 0;
  }
  int ok = fputs(text, file) >= 0;
  return fclose(file) == 0 && ok;
}

int main(void)
{
  const char *tmp = getenv("TMPDIR");
  if (!tmp || !*tmp) {
    tmp = "/tmp";
  }
  char root[512];
  CHECK(snprintf(root, sizeof(root), "%s/oc-window-state-XXXXXX", tmp) > 0);
  CHECK(mkdtemp(root) != NULL);
  CHECK(setenv("XDG_CONFIG_HOME", root, 1) == 0);

  OCWindowState state;
  CHECK(oc_window_state_load(&state) == 0);
  CHECK(state.width == 900 && state.height == 620);

  char dir[512];
  char path[512];
  CHECK(snprintf(dir, sizeof(dir), "%s/openclaw", root) > 0);
  CHECK(snprintf(path, sizeof(path), "%s/native.json", dir) > 0);
  CHECK(mkdir(dir, 0700) == 0);
  CHECK(write_text(path, "{\"x\":120,\"y\":80,\"width\":960,\"height\":600}\n"));
  CHECK(oc_window_state_load(&state) == 1);
  CHECK(state.x == 120 && state.y == 80);
  CHECK(state.width == 960 && state.height == 600);

  state.x = -40;
  state.y = 160;
  state.width = 1024;
  state.height = 700;
  CHECK(oc_window_state_save(&state) == 0);
  memset(&state, 0, sizeof(state));
  CHECK(oc_window_state_load(&state) == 1);
  CHECK(state.x == -40 && state.y == 160);
  CHECK(state.width == 1024 && state.height == 700);

  CHECK(write_text(path, "{\"x\":1,\"y\":2,\"width\":100,\"height\":600}\n"));
  CHECK(oc_window_state_load(&state) == 0);
  CHECK(state.width == 900 && state.height == 620);

  CHECK(write_text(path, "not json\n"));
  CHECK(oc_window_state_load(&state) == 0);
  CHECK(state.width == 900 && state.height == 620);

  CHECK(unlink(path) == 0);
  CHECK(rmdir(dir) == 0);
  CHECK(rmdir(root) == 0);
  puts("window_state: all tests passed");
  return 0;
}
