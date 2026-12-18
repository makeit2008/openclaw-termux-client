/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "window_state.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define OC_CONFIG_MAX 512

static void set_defaults(OCWindowState *state)
{
  state->x = 0;
  state->y = 0;
  state->width = 900;
  state->height = 620;
}

static int valid(const OCWindowState *state)
{
  return state->x >= -32768 && state->x <= 32768 && state->y >= -32768 &&
         state->y <= 32768 && state->width >= 640 && state->width <= 7680 &&
         state->height >= 480 && state->height <= 8640;
}

static int config_dir(char out[OC_CONFIG_MAX])
{
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && *xdg) {
    return snprintf(out, OC_CONFIG_MAX, "%s/openclaw", xdg) < OC_CONFIG_MAX;
  }
  const char *home = getenv("HOME");
  if (!home || !*home) {
    return 0;
  }
  return snprintf(out, OC_CONFIG_MAX, "%s/.config/openclaw", home) < OC_CONFIG_MAX;
}

static int config_path(char out[OC_CONFIG_MAX])
{
  char dir[OC_CONFIG_MAX];
  return config_dir(dir) && snprintf(out, OC_CONFIG_MAX, "%s/native.json", dir) < OC_CONFIG_MAX;
}

int oc_window_state_load(OCWindowState *state)
{
  set_defaults(state);
  char path[OC_CONFIG_MAX];
  if (!config_path(path)) {
    return 0;
  }
  FILE *file = fopen(path, "r");
  if (!file) {
    return 0;
  }
  char json[1024];
  size_t size = fread(json, 1, sizeof(json) - 1, file);
  int read_error = ferror(file);
  fclose(file);
  if (read_error) {
    return 0;
  }
  json[size] = '\0';

  OCWindowState loaded;
  int end = -1;
  int fields = sscanf(json,
                      " { \"x\" : %d , \"y\" : %d , \"width\" : %d , \"height\" : %d } %n",
                      &loaded.x, &loaded.y, &loaded.width, &loaded.height, &end);
  if (fields != 4 || end < 0 || json[end] != '\0' || !valid(&loaded)) {
    return 0;
  }
  *state = loaded;
  return 1;
}

int oc_window_state_save(const OCWindowState *state)
{
  if (!valid(state)) {
    return -1;
  }
  char dir[OC_CONFIG_MAX];
  char path[OC_CONFIG_MAX];
  if (!config_dir(dir) || !config_path(path)) {
    return -1;
  }

  char *slash = strrchr(dir, '/');
  if (!slash) {
    return -1;
  }
  *slash = '\0';
  if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
    *slash = '/';
    return -1;
  }
  *slash = '/';
  if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
    return -1;
  }

  char tmp[OC_CONFIG_MAX];
  if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) {
    return -1;
  }
  FILE *file = fopen(tmp, "w");
  if (!file) {
    return -1;
  }
  int ok = fprintf(file, "{\"x\":%d,\"y\":%d,\"width\":%d,\"height\":%d}\n",
                   state->x, state->y, state->width, state->height) > 0;
  if (fclose(file) != 0) {
    ok = 0;
  }
  if (!ok || rename(tmp, path) != 0) {
    remove(tmp);
    return -1;
  }
  return 0;
}
