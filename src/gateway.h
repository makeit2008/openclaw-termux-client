/* 网关健康探测：后台线程做 HTTP GET，UI 线程只读结果。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_GATEWAY_H
#define OC_GATEWAY_H

#define OC_DEFAULT_GATEWAY "127.0.0.1:18789"
#define OC_PROBE_INTERVAL_S 3

/* 状态：0 未知，1 正常（HTTP 200），2 有响应但非 200，3 不可达。 */
int oc_gw_health(void);
int oc_gw_ready(void);

/* 当前网关地址 "host:port"。 */
void oc_gw_address(char *out, unsigned long outlen);
void oc_gw_set_address(const char *spec);

/* 拆 "host:port"，缺省端口 18789。 */
void oc_gw_split(const char *spec, char *host, unsigned long hostlen, int *port);

/* 启动后台探测线程。 */
void oc_gw_start_probe(void);

#endif
