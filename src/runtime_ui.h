/* 运行时面板视图；任务执行本身由 runtime.c 负责。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_RUNTIME_UI_H
#define OC_RUNTIME_UI_H

#include "BUI_kit.h"
#include "runtime.h"

typedef struct {
  BKNode *channel;
  BKNode *install;
  BKNode *update;
  BKNode *status;
  BKNode *scroll;
  BKNode *log;
  unsigned generation;
  int log_count;
} OCRuntimeUI;

void oc_runtime_ui_build(OCRuntimeUI *ui, BKNode *parent);
void oc_runtime_ui_sync(OCRuntimeUI *ui, const OCRuntimeSnapshot *snapshot);

#endif
