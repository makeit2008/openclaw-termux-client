/* SSH 建连错误分类：仅明确的临时故障允许自动重试。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_SSH_H
#define OC_SSH_H

int oc_ssh_retryable(const char *message);

#endif
