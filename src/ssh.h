/* SSH 建连错误分类：仅明确的临时故障允许自动重试。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_SSH_H
#define OC_SSH_H

#define OC_SSH_DETAIL_MAX 1024
#define OC_SSH_MAX_ATTEMPTS 3

typedef enum {
  OC_SSH_IDLE = 0,
  OC_SSH_ACTIVE,
  OC_SSH_FAILED
} OCSSHPhase;

typedef struct {
  OCSSHPhase phase;
  int active;
  int attempt;
  int local_port;
  int exit_code;
  char detail[OC_SSH_DETAIL_MAX];
} OCSSHSnapshot;

int oc_ssh_retryable(const char *message);

void oc_ssh_init(void);
int oc_ssh_start(const char *target, int remote_port);
void oc_ssh_snapshot(OCSSHSnapshot *snapshot);
void oc_ssh_stop(void);

#endif
