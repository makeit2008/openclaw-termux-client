/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ssh.h"

#include "connection.h"
#include "logbuf.h"
#include "process.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <netinet/in.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <time.h>
#include <unistd.h>

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid;
static int g_cancel;
static char g_target[OC_CONNECTION_SSH_MAX];
static int g_remote_port;
static OCSSHSnapshot g_snapshot;

typedef struct {
  char error[OC_SSH_DETAIL_MAX];
  size_t used;
} OCSSHOutput;

static int contains_case(const char *text, const char *needle)
{
  size_t length = strlen(needle);
  for (const char *start = text; *start; start++) {
    size_t i = 0;
    while (i < length && start[i] &&
           tolower((unsigned char)start[i]) == tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == length) {
      return 1;
    }
  }
  return 0;
}

int oc_ssh_retryable(const char *message)
{
  if (!message) {
    return 0;
  }
  static const char *const transient[] = {
      "connection refused",
      "connection reset by peer",
      "kex_exchange_identification: read:",
      "ssh_exchange_identification: connection closed",
      "connection timed out during banner exchange",
      "temporary failure in name resolution",
      "network is unreachable",
      "no route to host",
  };
  for (size_t i = 0; i < sizeof(transient) / sizeof(transient[0]); i++) {
    if (contains_case(message, transient[i])) {
      return 1;
    }
  }
  return 0;
}

void oc_ssh_init(void)
{
  pthread_mutex_lock(&g_lock);
  memset(&g_snapshot, 0, sizeof(g_snapshot));
  g_snapshot.phase = OC_SSH_IDLE;
  snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "SSH 隧道尚未启动");
  g_cancel = 0;
  pthread_mutex_unlock(&g_lock);
}

void oc_ssh_snapshot(OCSSHSnapshot *snapshot)
{
  pthread_mutex_lock(&g_lock);
  *snapshot = g_snapshot;
  pthread_mutex_unlock(&g_lock);
}

static int ssh_cancelled(void *userdata)
{
  (void)userdata;
  pthread_mutex_lock(&g_lock);
  int cancelled = g_cancel;
  pthread_mutex_unlock(&g_lock);
  return cancelled;
}

static void ssh_line(void *userdata, const char *stream, const char *line)
{
  OCSSHOutput *output = userdata;
  oc_log("[ssh:%s] %s", stream, line);
  if (strcmp(stream, "stderr") != 0) {
    return;
  }
  size_t length = strlen(line);
  if (output->used + length + 2 < sizeof(output->error)) {
    memcpy(output->error + output->used, line, length);
    output->used += length;
    output->error[output->used++] = '\n';
    output->error[output->used] = '\0';
  }
}

static int port_available(int port)
{
  int fd = socket(AF_INET, SOCK_STREAM, 0);
  if (fd < 0) {
    return 0;
  }
  struct sockaddr_in address;
  memset(&address, 0, sizeof(address));
  address.sin_family = AF_INET;
  address.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  address.sin_port = htons((unsigned short)port);
  int available = bind(fd, (struct sockaddr *)&address, sizeof(address)) == 0;
  close(fd);
  return available;
}

static int choose_local_port(int preferred, const char *target)
{
  if (port_available(preferred)) {
    return preferred;
  }
  unsigned long hash = 2166136261u;
  for (const unsigned char *p = (const unsigned char *)target; *p; p++) {
    hash = (hash ^ *p) * 16777619u;
  }
  for (int offset = 0; offset < 32; offset++) {
    int candidate = 49152 + (int)((hash + (unsigned long)offset) % 16384);
    if (port_available(candidate)) {
      return candidate;
    }
  }
  return 0;
}

static void update_active(int attempt, const char *detail)
{
  pthread_mutex_lock(&g_lock);
  g_snapshot.attempt = attempt;
  snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "%s", detail);
  pthread_mutex_unlock(&g_lock);
}

static int retry_delay(int seconds)
{
  for (int elapsed = 0; elapsed < seconds * 10; elapsed++) {
    if (ssh_cancelled(NULL)) {
      return 0;
    }
    struct timespec delay = {0, 100000000};
    nanosleep(&delay, NULL);
  }
  return !ssh_cancelled(NULL);
}

static void *ssh_worker(void *userdata)
{
  (void)userdata;
  char target[OC_CONNECTION_SSH_MAX];
  snprintf(target, sizeof(target), "%s", g_target);
  char *host = strchr(target, '@');
  host = host ? host + 1 : target;
  char *colon = strrchr(host, ':');
  char ssh_port[16] = {0};
  if (colon) {
    snprintf(ssh_port, sizeof(ssh_port), "%s", colon + 1);
    *colon = '\0';
  }

  char forward[96];
  snprintf(forward, sizeof(forward), "127.0.0.1:%d:127.0.0.1:%d", g_snapshot.local_port,
           g_remote_port);
  const char *override = getenv("OPENCLAW_NATIVE_SSH");
  char *executable = (char *)(override && *override ? override : "ssh");
  static const char *const options[] = {
      "BatchMode=yes",          "StrictHostKeyChecking=yes", "ExitOnForwardFailure=yes",
      "ConnectTimeout=5",       "ControlMaster=no",          "ControlPath=none",
      "ControlPersist=no",      "ForkAfterAuthentication=no", "ServerAliveInterval=15",
      "ServerAliveCountMax=3",
  };

  int result = -1;
  OCSSHOutput output = {0};
  for (int attempt = 1; attempt <= OC_SSH_MAX_ATTEMPTS; attempt++) {
    if (ssh_cancelled(NULL)) {
      break;
    }
    char detail[128];
    snprintf(detail, sizeof(detail), "正在建立 SSH 隧道（第 %d/%d 次）", attempt,
             OC_SSH_MAX_ATTEMPTS);
    update_active(attempt, detail);

    char *args[40];
    int count = 0;
    args[count++] = executable;
    args[count++] = "-N";
    args[count++] = "-L";
    args[count++] = forward;
    if (ssh_port[0]) {
      args[count++] = "-p";
      args[count++] = ssh_port;
    }
    for (size_t i = 0; i < sizeof(options) / sizeof(options[0]); i++) {
      args[count++] = "-o";
      args[count++] = (char *)options[i];
    }
    args[count++] = "--";
    args[count++] = target;
    args[count] = NULL;

    memset(&output, 0, sizeof(output));
    oc_log("启动 SSH 隧道：本地端口 %d，第 %d 次尝试", g_snapshot.local_port, attempt);
    result = oc_process_run(args, ssh_line, ssh_cancelled, &output);
    if (ssh_cancelled(NULL)) {
      break;
    }
    if (!oc_ssh_retryable(output.error) || attempt == OC_SSH_MAX_ATTEMPTS) {
      break;
    }
    oc_log("SSH 临时连接故障，%d 秒后重试（下一次 %d/%d）", attempt, attempt + 1,
           OC_SSH_MAX_ATTEMPTS);
    snprintf(detail, sizeof(detail), "临时连接故障，正在等待第 %d 次重试", attempt + 1);
    update_active(attempt, detail);
    if (!retry_delay(attempt)) {
      break;
    }
  }

  pthread_mutex_lock(&g_lock);
  g_snapshot.active = 0;
  g_snapshot.exit_code = result;
  if (g_cancel) {
    g_snapshot.phase = OC_SSH_IDLE;
    g_snapshot.exit_code = 0;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "SSH 隧道已断开");
  }
  else {
    g_snapshot.phase = OC_SSH_FAILED;
    if (output.error[0]) {
      snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "SSH 连接失败：%s", output.error);
    }
    else {
      snprintf(g_snapshot.detail, sizeof(g_snapshot.detail),
               "SSH 连接失败或已关闭（退出码 %d），请检查主机密钥和 SSH 密钥", result);
    }
  }
  pthread_mutex_unlock(&g_lock);
  oc_log("SSH 隧道结束，退出码 %d", result);
  return NULL;
}

int oc_ssh_start(const char *target, int remote_port)
{
  OCConnectionConfig config;
  oc_connection_defaults(&config);
  config.mode = OC_CONNECTION_REMOTE;
  config.transport = OC_TRANSPORT_SSH;
  config.configured = 1;
  config.remote_port = remote_port;
  snprintf(config.ssh_target, sizeof(config.ssh_target), "%s", target ? target : "");
  char error[200];
  if (oc_connection_validate(&config, error, sizeof(error)) != 0) {
    pthread_mutex_lock(&g_lock);
    g_snapshot.phase = OC_SSH_FAILED;
    g_snapshot.active = 0;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "%s", error);
    pthread_mutex_unlock(&g_lock);
    return -1;
  }

  int local_port = choose_local_port(remote_port, config.ssh_target);
  if (!local_port) {
    pthread_mutex_lock(&g_lock);
    g_snapshot.phase = OC_SSH_FAILED;
    g_snapshot.active = 0;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "没有可用的本地 SSH 转发端口");
    pthread_mutex_unlock(&g_lock);
    return -1;
  }

  pthread_mutex_lock(&g_lock);
  if (g_snapshot.active) {
    pthread_mutex_unlock(&g_lock);
    return -1;
  }
  if (g_thread_valid) {
    pthread_join(g_thread, NULL);
    g_thread_valid = 0;
  }
  snprintf(g_target, sizeof(g_target), "%s", config.ssh_target);
  g_remote_port = remote_port;
  g_cancel = 0;
  memset(&g_snapshot, 0, sizeof(g_snapshot));
  g_snapshot.phase = OC_SSH_ACTIVE;
  g_snapshot.active = 1;
  g_snapshot.local_port = local_port;
  snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "正在启动 SSH 隧道");
  int created = pthread_create(&g_thread, NULL, ssh_worker, NULL) == 0;
  if (created) {
    g_thread_valid = 1;
  }
  else {
    g_snapshot.active = 0;
    g_snapshot.phase = OC_SSH_FAILED;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "无法启动 SSH 后台任务");
  }
  pthread_mutex_unlock(&g_lock);
  return created ? 0 : -1;
}

void oc_ssh_stop(void)
{
  pthread_mutex_lock(&g_lock);
  g_cancel = 1;
  pthread_t thread = g_thread;
  int valid = g_thread_valid;
  g_thread_valid = 0;
  pthread_mutex_unlock(&g_lock);
  if (valid) {
    pthread_join(thread, NULL);
  }
  pthread_mutex_lock(&g_lock);
  g_cancel = 0;
  pthread_mutex_unlock(&g_lock);
}
