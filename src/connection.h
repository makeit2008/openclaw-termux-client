/* 连接配置与校验。凭据不属于此结构，避免意外持久化或写日志。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_CONNECTION_H
#define OC_CONNECTION_H

#include <stddef.h>

#define OC_CONNECTION_URL_MAX 512
#define OC_CONNECTION_SSH_MAX 256

typedef enum {
  OC_CONNECTION_LOCAL = 0,
  OC_CONNECTION_REMOTE = 1
} OCConnectionMode;

typedef enum {
  OC_TRANSPORT_DIRECT = 0,
  OC_TRANSPORT_SSH = 1
} OCConnectionTransport;

typedef enum {
  OC_AUTH_TOKEN = 0,
  OC_AUTH_PASSWORD = 1
} OCConnectionAuth;

typedef struct {
  OCConnectionMode mode;
  OCConnectionTransport transport;
  OCConnectionAuth auth;
  char url[OC_CONNECTION_URL_MAX];
  char ssh_target[OC_CONNECTION_SSH_MAX];
  int remote_port;
  int configured;
} OCConnectionConfig;

void oc_connection_defaults(OCConnectionConfig *config);

/* 就地去除首尾空白并规范化 URL；失败返回 -1 和可展示的中文错误。 */
int oc_connection_validate(OCConnectionConfig *config, char *error, size_t error_size);

/* 解析完整十进制端口；空串、垃圾后缀、溢出和越界均返回 -1。 */
int oc_connection_parse_port(const char *text);

/* 非敏感连接摘要，供状态栏显示。 */
int oc_connection_display_address(const OCConnectionConfig *config, char *out, size_t out_size);

/* 加载/原子保存 $XDG_CONFIG_HOME/openclaw/connection.json，绝不包含凭据。 */
int oc_connection_load(OCConnectionConfig *config);
int oc_connection_save(const OCConnectionConfig *config);

#endif
