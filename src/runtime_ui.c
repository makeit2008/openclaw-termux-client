/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "runtime_ui.h"

#include "logbuf.h"
#include "ui.h"

#include <stdio.h>
#include <string.h>

void oc_runtime_ui_build(OCRuntimeUI *ui, BKNode *parent)
{
  memset(ui, 0, sizeof(*ui));
  ui->log_count = -1;

  BKNode *section = oc_pack(parent, oc_frame(5), SIDE_TOP, 1, FILL_BOTH);
  oc_pack(section, oc_label("OPENCLAW RUNTIME"), SIDE_TOP, 0, FILL_X);

  BKNode *actions = oc_pack(section, oc_frame(4), SIDE_TOP, 0, FILL_X);
  ui->channel = BK_node_new("dropdown");
  const char *channels[] = {"Stable", "Beta", "Development"};
  BK_set_strs(ui->channel, "items", channels, 3);
  BK_set_num(ui->channel, "value", OC_CHANNEL_STABLE);
  oc_pack(actions, ui->channel, SIDE_LEFT, 1, FILL_X);
  ui->install = oc_pack(actions, oc_button("安装运行时", 126), SIDE_LEFT, 0, 0);
  ui->update = oc_pack(actions, oc_button("更新运行时", 126), SIDE_LEFT, 0, 0);
  ui->status = oc_pack(section, oc_label("尚未检查 OpenClaw CLI"), SIDE_TOP, 0, FILL_X);

  ui->scroll = oc_pack(section, BK_node_new("scroll"), SIDE_TOP, 1, FILL_BOTH);
  BK_set_num(ui->scroll, "rows", 6);
  ui->log = oc_label("暂无安装或更新日志");
  BK_node_add(ui->scroll, ui->log, -1);
}

void oc_runtime_ui_sync(OCRuntimeUI *ui, const OCRuntimeSnapshot *snapshot)
{
  const int running = snapshot->phase == OC_RUNTIME_RUNNING;
  const char *install_text;
  if (running && snapshot->action == OC_RUNTIME_INSTALL) {
    install_text = "正在安装…";
  }
  else if (snapshot->phase == OC_RUNTIME_FAILED && snapshot->action == OC_RUNTIME_INSTALL) {
    install_text = snapshot->cli_available ? "重试修复" : "重试安装";
  }
  else {
    install_text = snapshot->cli_available ? "修复运行时" : "安装运行时";
  }
  BK_set_str(ui->install, "text", install_text);
  BK_set_str(ui->update, "text",
             running && snapshot->action == OC_RUNTIME_UPDATE ? "正在更新…" : "更新运行时");
  BK_set_num(ui->install, "enabled", !running);
  BK_set_num(ui->update, "enabled", !running && snapshot->cli_available);
  BK_set_num(ui->channel, "enabled", !running);

  if (ui->generation != snapshot->generation) {
    BK_set_num(ui->channel, "value", snapshot->channel);
    ui->generation = snapshot->generation;
  }

  const char *phase = snapshot->phase == OC_RUNTIME_RUNNING ? "运行中" :
                      snapshot->phase == OC_RUNTIME_SUCCESS ? "完成" :
                      snapshot->phase == OC_RUNTIME_FAILED ? "失败" : "待命";
  char status[OC_RUNTIME_DETAIL_MAX + 32];
  snprintf(status, sizeof(status), "%s · %s", phase, snapshot->detail);
  BK_set_str(ui->status, "text", status);
  BK_node_invalidate(ui->status);

  const int count = oc_log_count();
  if (ui->log_count != count) {
    const char *text = oc_log_text();
    BK_set_str(ui->log, "text", count && *text ? text : "暂无安装或更新日志");
    if (count > 0) {
      BK_set_num(ui->scroll, "scroll", count * 32);
    }
    BK_node_invalidate(ui->log);
    ui->log_count = count;
  }
}
