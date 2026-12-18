/* 固定 200 行的环形缓冲：超界就覆盖最老的，安装日志再长也不会撑爆内存。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "logbuf.h"

#include <stdarg.h>
#include <stdio.h>
#include <string.h>
#include <pthread.h>

static char g_lines[OC_LOG_LINES][OC_LOG_WIDTH];
static int g_head;  /* 下一条写入位置 */
static int g_count; /* 已写入的总条数，可能大于 OC_LOG_LINES */
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static char g_flat[OC_LOG_LINES * OC_LOG_WIDTH];

void oc_log(const char *fmt, ...)
{
  char buf[OC_LOG_WIDTH];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(buf, sizeof(buf), fmt, ap);
  va_end(ap);

  pthread_mutex_lock(&g_lock);
  snprintf(g_lines[g_head], OC_LOG_WIDTH, "%s", buf);
  g_head = (g_head + 1) % OC_LOG_LINES;
  g_count++;
  pthread_mutex_unlock(&g_lock);
}

int oc_log_count(void)
{
  pthread_mutex_lock(&g_lock);
  int n = g_count;
  pthread_mutex_unlock(&g_lock);
  return n;
}

void oc_log_clear(void)
{
  pthread_mutex_lock(&g_lock);
  g_head = 0;
  g_count = 0;
  pthread_mutex_unlock(&g_lock);
}

const char *oc_log_text(void)
{
  pthread_mutex_lock(&g_lock);
  int shown = g_count < OC_LOG_LINES ? g_count : OC_LOG_LINES;
  int start = g_count < OC_LOG_LINES ? 0 : g_head;
  size_t off = 0;
  g_flat[0] = '\0';
  for (int i = 0; i < shown && off + 2 < sizeof(g_flat); i++) {
    const char *line = g_lines[(start + i) % OC_LOG_LINES];
    size_t len = strlen(line);
    if (off + len + 2 >= sizeof(g_flat)) {
      break;
    }
    memcpy(g_flat + off, line, len);
    off += len;
    g_flat[off++] = '\n';
    g_flat[off] = '\0';
  }
  pthread_mutex_unlock(&g_lock);
  return g_flat;
}
