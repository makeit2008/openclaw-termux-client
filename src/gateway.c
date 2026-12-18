/* 只依赖 POSIX socket，不引 libcurl：Termux 上少一个依赖就少一份移植成本。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "gateway.h"
#include "logbuf.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <unistd.h>
#include <pthread.h>
#include <sys/socket.h>
#include <sys/time.h>
#include <netdb.h>

static volatile int g_health;
static volatile int g_ready;
static char g_gateway[128] = OC_DEFAULT_GATEWAY;
static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;

int oc_gw_health(void)
{
  return g_health;
}

int oc_gw_ready(void)
{
  return g_ready;
}

void oc_gw_address(char *out, unsigned long outlen)
{
  pthread_mutex_lock(&g_lock);
  snprintf(out, outlen, "%s", g_gateway);
  pthread_mutex_unlock(&g_lock);
}

void oc_gw_set_address(const char *spec)
{
  if (!spec || !*spec) {
    return;
  }
  pthread_mutex_lock(&g_lock);
  snprintf(g_gateway, sizeof(g_gateway), "%s", spec);
  pthread_mutex_unlock(&g_lock);
  oc_log("网关地址改为 %s，重新探测", spec);
}

void oc_gw_split(const char *spec, char *host, unsigned long hostlen, int *port)
{
  const char *colon = strrchr(spec, ':');
  if (colon && colon != spec) {
    unsigned long len = (unsigned long)(colon - spec);
    if (len >= hostlen) {
      len = hostlen - 1;
    }
    memcpy(host, spec, len);
    host[len] = '\0';
    *port = atoi(colon + 1);
    if (*port <= 0) {
      *port = 18789;
    }
  }
  else {
    snprintf(host, hostlen, "%s", spec);
    *port = 18789;
  }
}

/* 发一个最简单的 HTTP/1.0 GET，返回状态码；网络失败返回 -1。 */
static int http_status(const char *host, int port, const char *path, int timeout_ms)
{
  char portbuf[16];
  snprintf(portbuf, sizeof(portbuf), "%d", port);

  struct addrinfo hints, *res = NULL;
  memset(&hints, 0, sizeof(hints));
  hints.ai_family = AF_UNSPEC;
  hints.ai_socktype = SOCK_STREAM;
  if (getaddrinfo(host, portbuf, &hints, &res) != 0 || !res) {
    return -1;
  }

  int fd = socket(res->ai_family, res->ai_socktype, res->ai_protocol);
  if (fd < 0) {
    freeaddrinfo(res);
    return -1;
  }

  struct timeval tv = {timeout_ms / 1000, (timeout_ms % 1000) * 1000};
  setsockopt(fd, SOL_SOCKET, SO_RCVTIMEO, &tv, sizeof(tv));
  setsockopt(fd, SOL_SOCKET, SO_SNDTIMEO, &tv, sizeof(tv));

  if (connect(fd, res->ai_addr, res->ai_addrlen) != 0) {
    close(fd);
    freeaddrinfo(res);
    return -1;
  }
  freeaddrinfo(res);

  char req[256];
  int n = snprintf(req, sizeof(req),
                   "GET %s HTTP/1.0\r\nHost: %s\r\nConnection: close\r\n\r\n", path, host);
  if (send(fd, req, (size_t)n, 0) != n) {
    close(fd);
    return -1;
  }

  char buf[256];
  ssize_t got = recv(fd, buf, sizeof(buf) - 1, 0);
  close(fd);
  if (got <= 0) {
    return -1;
  }
  buf[got] = '\0';

  const char *sp = strchr(buf, ' '); /* "HTTP/1.1 200 OK" */
  return sp ? atoi(sp + 1) : -1;
}

static void *probe_thread(void *arg)
{
  (void)arg;
  int last = -1;
  for (;;) {
    char spec[128];
    oc_gw_address(spec, sizeof(spec));

    char host[128];
    int port = 18789;
    oc_gw_split(spec, host, sizeof(host), &port);

    int h = http_status(host, port, "/healthz", 1500);
    int r = h == 200 ? http_status(host, port, "/readyz", 1500) : -1;

    g_health = h == 200 ? 1 : (h < 0 ? 3 : 2);
    g_ready = r == 200 ? 1 : (r < 0 ? 3 : 2);

    /* 状态变化才记日志，避免每 3 秒刷一条。 */
    if (g_health != last) {
      oc_log("探测 %s：healthz=%d readyz=%d", spec, h, r);
      last = g_health;
    }

    sleep(OC_PROBE_INTERVAL_S);
  }
  return NULL;
}

void oc_gw_start_probe(void)
{
  pthread_t th;
  pthread_create(&th, NULL, probe_thread, NULL);
  pthread_detach(th);
}
