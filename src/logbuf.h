/* 内存日志环形缓冲。安装、聊天、网关日志都走这里，避免往 stderr 刷屏。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_LOGBUF_H
#define OC_LOGBUF_H

#define OC_LOG_LINES 200
#define OC_LOG_WIDTH 512

/* 追加一条日志（自动加换行截断）。线程安全。 */
void oc_log(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

/* 取出全部日志，用换行连接。返回静态缓冲，只在 UI 线程调用。 */
const char *oc_log_text(void);

/* 当前日志行数，供面板判断是否有新内容。 */
int oc_log_count(void);

void oc_log_clear(void);

#endif
