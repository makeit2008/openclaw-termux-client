/* OpenClaw CLI 探测、安装/修复与更新任务。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_RUNTIME_H
#define OC_RUNTIME_H

#define OC_RUNTIME_DETAIL_MAX 256

typedef enum {
  OC_CHANNEL_STABLE = 0,
  OC_CHANNEL_BETA = 1,
  OC_CHANNEL_DEV = 2
} OCInstallChannel;

typedef enum {
  OC_RUNTIME_NONE = 0,
  OC_RUNTIME_DETECT,
  OC_RUNTIME_INSTALL,
  OC_RUNTIME_UPDATE
} OCRuntimeAction;

typedef enum {
  OC_RUNTIME_IDLE = 0,
  OC_RUNTIME_RUNNING,
  OC_RUNTIME_SUCCESS,
  OC_RUNTIME_FAILED
} OCRuntimePhase;

typedef struct {
  OCRuntimeAction action;
  OCRuntimePhase phase;
  OCInstallChannel channel;
  int cli_available;
  int exit_code;
  unsigned generation;
  char detail[OC_RUNTIME_DETAIL_MAX];
} OCRuntimeSnapshot;

const char *oc_runtime_channel_name(OCInstallChannel channel);
const char *oc_runtime_channel_version(OCInstallChannel channel);

void oc_runtime_init(void);
/* 同一时刻只允许一个任务；正在运行时返回 -1。 */
int oc_runtime_start(OCRuntimeAction action, OCInstallChannel channel);
void oc_runtime_snapshot(OCRuntimeSnapshot *snapshot);
/* 请求取消当前进程组并等待后台线程退出。 */
void oc_runtime_shutdown(void);

#endif
