/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "logbuf.h"
#include "runtime_ui.h"
#include "ui.h"

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

int main(void)
{
  BKNode *root = oc_frame(0);
  BKNode *first = oc_pack(root, oc_label("first"), SIDE_TOP, 0, FILL_X);
  BKNode *last = oc_pack(root, oc_label("last"), SIDE_TOP, 0, FILL_X);
  BKNode *details = oc_frame(4);
  CHECK(oc_pack_at(root, details, 1, SIDE_TOP, 0, FILL_X) == details);
  CHECK(BK_node_parent(details) == root);
  CHECK(BK_node_child(root, 0) == first);
  CHECK(BK_node_child(root, 1) == details);
  CHECK(BK_node_child(root, 2) == last);
  CHECK(BK_geom_manager(details) == BK_GEOM_PACK);
  CHECK(BK_geom_get(details, "side") == SIDE_TOP);
  CHECK(BK_geom_get(details, "expand") == 0);
  CHECK(BK_geom_get(details, "fill") == FILL_X);
  BK_node_free(root);

  root = oc_frame(0);
  OCRuntimeUI runtime_ui;
  oc_runtime_ui_build(&runtime_ui, root);
  CHECK(BK_node_parent(runtime_ui.channel) != NULL);
  CHECK(BK_node_parent(runtime_ui.scroll) != NULL);
  CHECK(strcmp(BK_node_type(runtime_ui.scroll), "scroll") == 0);

  OCRuntimeSnapshot snapshot = {0};
  snapshot.phase = OC_RUNTIME_IDLE;
  snapshot.channel = OC_CHANNEL_STABLE;
  snprintf(snapshot.detail, sizeof(snapshot.detail), "尚未检查");
  oc_runtime_ui_sync(&runtime_ui, &snapshot);
  CHECK(strcmp(BK_get_str(runtime_ui.install, "text"), "安装运行时") == 0);
  CHECK(BK_get_num(runtime_ui.update, "enabled") == 0);
  CHECK(strstr(BK_get_str(runtime_ui.status, "text"), "尚未检查") != NULL);

  snapshot.cli_available = 1;
  snapshot.phase = OC_RUNTIME_RUNNING;
  snapshot.action = OC_RUNTIME_INSTALL;
  snprintf(snapshot.detail, sizeof(snapshot.detail), "正在修复");
  oc_runtime_ui_sync(&runtime_ui, &snapshot);
  CHECK(strcmp(BK_get_str(runtime_ui.install, "text"), "正在安装…") == 0);
  CHECK(BK_get_num(runtime_ui.install, "enabled") == 0);
  CHECK(BK_get_num(runtime_ui.update, "enabled") == 0);
  CHECK(BK_get_num(runtime_ui.channel, "enabled") == 0);

  snapshot.phase = OC_RUNTIME_FAILED;
  snprintf(snapshot.detail, sizeof(snapshot.detail), "网络失败");
  oc_runtime_ui_sync(&runtime_ui, &snapshot);
  CHECK(strcmp(BK_get_str(runtime_ui.install, "text"), "重试修复") == 0);
  CHECK(BK_get_num(runtime_ui.install, "enabled") == 1);
  CHECK(BK_get_num(runtime_ui.update, "enabled") == 1);
  CHECK(BK_get_num(runtime_ui.channel, "enabled") == 1);

  oc_log_clear();
  oc_log("first line");
  oc_runtime_ui_sync(&runtime_ui, &snapshot);
  CHECK(strstr(BK_get_str(runtime_ui.log, "text"), "first line") != NULL);
  oc_log("second line");
  oc_runtime_ui_sync(&runtime_ui, &snapshot);
  CHECK(strstr(BK_get_str(runtime_ui.log, "text"), "second line") != NULL);
  CHECK(BK_get_num(runtime_ui.scroll, "scroll") > 0);

  BK_node_free(root);
  puts("ui: all tests passed");
  return 0;
}
