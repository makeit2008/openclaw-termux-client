/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "runtime.h"

#include "logbuf.h"
#include "process.h"

#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define OC_RUNTIME_PATH_MAX 512

static pthread_mutex_t g_lock = PTHREAD_MUTEX_INITIALIZER;
static pthread_t g_thread;
static int g_thread_valid;
static int g_cancel;
static OCRuntimeAction g_requested_action;
static OCInstallChannel g_requested_channel;
static OCRuntimeSnapshot g_snapshot;

const char *oc_runtime_channel_name(OCInstallChannel channel)
{
  switch (channel) {
    case OC_CHANNEL_STABLE: return "stable";
    case OC_CHANNEL_BETA: return "beta";
    case OC_CHANNEL_DEV: return "dev";
  }
  return NULL;
}

const char *oc_runtime_channel_version(OCInstallChannel channel)
{
  switch (channel) {
    case OC_CHANNEL_STABLE: return "latest";
    case OC_CHANNEL_BETA: return "beta";
    case OC_CHANNEL_DEV: return "main";
  }
  return NULL;
}

void oc_runtime_init(void)
{
  pthread_mutex_lock(&g_lock);
  memset(&g_snapshot, 0, sizeof(g_snapshot));
  g_snapshot.action = OC_RUNTIME_NONE;
  g_snapshot.phase = OC_RUNTIME_IDLE;
  g_snapshot.channel = OC_CHANNEL_STABLE;
  snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "尚未检查 OpenClaw CLI");
  g_cancel = 0;
  pthread_mutex_unlock(&g_lock);
}

void oc_runtime_snapshot(OCRuntimeSnapshot *snapshot)
{
  pthread_mutex_lock(&g_lock);
  *snapshot = g_snapshot;
  pthread_mutex_unlock(&g_lock);
}

static int runtime_cancelled(void *userdata)
{
  (void)userdata;
  pthread_mutex_lock(&g_lock);
  int cancelled = g_cancel;
  pthread_mutex_unlock(&g_lock);
  return cancelled;
}

static void runtime_line(void *userdata, const char *stream, const char *line)
{
  (void)userdata;
  oc_log("[%s] %s", stream, line);
}

static int locate_cli(char *out, size_t size)
{
  const char *override = getenv("OPENCLAW_NATIVE_CLI");
  if (override && *override) {
    if (snprintf(out, size, "%s", override) >= (int)size || access(out, X_OK) != 0) {
      return 0;
    }
    return 1;
  }

  const char *home = getenv("HOME");
  if (home && *home) {
    if (snprintf(out, size, "%s/.openclaw/bin/openclaw", home) < (int)size &&
        access(out, X_OK) == 0) {
      return 1;
    }
  }
  snprintf(out, size, "openclaw");
  return 1;
}

static int detect_cli(char *cli, size_t size)
{
  if (!locate_cli(cli, size)) {
    oc_log("未找到 OpenClaw CLI");
    return 0;
  }
  oc_log("检查 CLI：%s --version", cli);
  char *args[] = {cli, "--version", NULL};
  int result = oc_process_run(args, runtime_line, runtime_cancelled, NULL);
  if (result != 0) {
    oc_log("CLI 不可用，退出码 %d", result);
    return 0;
  }
  return 1;
}

static int run_installer(OCInstallChannel channel)
{
  char prefix[OC_RUNTIME_PATH_MAX];
  const char *home = getenv("HOME");
  if (!home || !*home || snprintf(prefix, sizeof(prefix), "%s/.openclaw", home) >=
                              (int)sizeof(prefix)) {
    oc_log("无法确定安装目录：HOME 未设置或路径过长");
    return -1;
  }

  char downloaded[OC_RUNTIME_PATH_MAX] = {0};
  const char *script = getenv("OPENCLAW_NATIVE_INSTALLER");
  if (!script || !*script) {
    const char *tmp = getenv("TMPDIR");
    if (!tmp || !*tmp) {
      tmp = "/tmp";
    }
    if (snprintf(downloaded, sizeof(downloaded), "%s/openclaw-native-install-XXXXXX", tmp) >=
        (int)sizeof(downloaded)) {
      return -1;
    }
    int fd = mkstemp(downloaded);
    if (fd < 0) {
      oc_log("无法创建安装脚本临时文件");
      return -1;
    }
    close(fd);
    char *download[] = {"curl", "-fsSL", "--proto", "=https", "--tlsv1.2",
                        "https://openclaw.ai/install-cli.sh", "--output", downloaded, NULL};
    oc_log("下载官方安装脚本");
    int result = oc_process_run(download, runtime_line, runtime_cancelled, NULL);
    if (result != 0) {
      unlink(downloaded);
      oc_log("安装脚本下载失败，退出码 %d", result);
      return result;
    }
    script = downloaded;
  }

  char git_dir[OC_RUNTIME_PATH_MAX];
  char *args[16];
  int count = 0;
  args[count++] = "bash";
  args[count++] = (char *)script;
  args[count++] = "--json";
  args[count++] = "--no-onboard";
  args[count++] = "--prefix";
  args[count++] = prefix;
  args[count++] = "--version";
  args[count++] = (char *)oc_runtime_channel_version(channel);
  if (channel == OC_CHANNEL_DEV) {
    args[count++] = "--install-method";
    args[count++] = "git";
    args[count++] = "--git-dir";
    if (snprintf(git_dir, sizeof(git_dir), "%s/dev/openclaw", prefix) >=
        (int)sizeof(git_dir)) {
      if (downloaded[0]) {
        unlink(downloaded);
      }
      oc_log("开发通道目录路径过长");
      return -1;
    }
    args[count++] = git_dir;
  }
  args[count] = NULL;

  oc_log("执行官方安装器：channel=%s version=%s", oc_runtime_channel_name(channel),
         oc_runtime_channel_version(channel));
  int result = oc_process_run(args, runtime_line, runtime_cancelled, NULL);
  if (downloaded[0]) {
    unlink(downloaded);
  }
  return result;
}

static void finish(OCRuntimeAction action, int result, int available, const char *detail)
{
  pthread_mutex_lock(&g_lock);
  g_snapshot.cli_available = available;
  g_snapshot.exit_code = result;
  if (g_cancel) {
    g_snapshot.phase = OC_RUNTIME_FAILED;
    g_snapshot.exit_code = result;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "操作已取消");
  }
  else {
    g_snapshot.phase = result == 0 ? OC_RUNTIME_SUCCESS : OC_RUNTIME_FAILED;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "%s", detail);
  }
  pthread_mutex_unlock(&g_lock);

  if (action == OC_RUNTIME_DETECT) {
    oc_log("CLI 探测完成：available=%d", available);
  }
  else {
    oc_log("%s：%s（退出码 %d）", action == OC_RUNTIME_INSTALL ? "安装/修复" : "更新",
           result == 0 ? "完成" : "失败", result);
  }
}

static void *runtime_worker(void *userdata)
{
  (void)userdata;
  OCRuntimeAction action = g_requested_action;
  OCInstallChannel channel = g_requested_channel;
  const char *channel_name = oc_runtime_channel_name(channel);
  if (!channel_name) {
    finish(action, -1, 0, "无效的发布通道");
    return NULL;
  }
  char cli[OC_RUNTIME_PATH_MAX] = {0};
  int available = detect_cli(cli, sizeof(cli));

  if (action == OC_RUNTIME_DETECT) {
    finish(action, 0, available, available ? "OpenClaw CLI 可用" : "未检测到 OpenClaw CLI");
    return NULL;
  }
  if (action == OC_RUNTIME_UPDATE && !available) {
    finish(action, -1, 0, "未检测到可用的 OpenClaw CLI，请先安装或修复");
    return NULL;
  }

  int result;
  if (action == OC_RUNTIME_INSTALL && available) {
    oc_log("使用现有 CLI 执行修复：channel=%s", channel_name);
    char *args[] = {cli, "update", "repair", "--channel",
                    (char *)oc_runtime_channel_name(channel), "--yes", "--no-restart", NULL};
    result = oc_process_run(args, runtime_line, runtime_cancelled, NULL);
  }
  else if (action == OC_RUNTIME_INSTALL) {
    result = run_installer(channel);
    if (result == 0) {
      available = detect_cli(cli, sizeof(cli));
      if (!available) {
        finish(action, -1, 0, "安装器已结束，但 OpenClaw CLI 仍不可用；请查看日志后重试");
        return NULL;
      }
    }
  }
  else {
    oc_log("更新 OpenClaw：channel=%s", channel_name);
    char *args[] = {cli, "update", "--channel", (char *)oc_runtime_channel_name(channel),
                    "--yes", "--no-restart", NULL};
    result = oc_process_run(args, runtime_line, runtime_cancelled, NULL);
  }

  const char *detail = result == 0
                           ? (action == OC_RUNTIME_INSTALL ? "OpenClaw 已安装并完成修复"
                                                           : "OpenClaw 运行时更新完成")
                           : (action == OC_RUNTIME_INSTALL ? "安装或修复失败，请查看日志后重试"
                                                           : "更新失败，请查看日志后重试");
  finish(action, result, available, detail);
  return NULL;
}

int oc_runtime_start(OCRuntimeAction action, OCInstallChannel channel)
{
  if (action < OC_RUNTIME_DETECT || action > OC_RUNTIME_UPDATE ||
      channel < OC_CHANNEL_STABLE || channel > OC_CHANNEL_DEV) {
    return -1;
  }

  pthread_mutex_lock(&g_lock);
  if (g_snapshot.phase == OC_RUNTIME_RUNNING) {
    pthread_mutex_unlock(&g_lock);
    return -1;
  }
  if (g_thread_valid) {
    pthread_join(g_thread, NULL);
    g_thread_valid = 0;
  }
  g_requested_action = action;
  g_requested_channel = channel;
  g_cancel = 0;
  g_snapshot.action = action;
  g_snapshot.channel = channel;
  g_snapshot.phase = OC_RUNTIME_RUNNING;
  g_snapshot.exit_code = 0;
  g_snapshot.generation++;
  snprintf(g_snapshot.detail, sizeof(g_snapshot.detail),
           action == OC_RUNTIME_DETECT ? "正在检查 OpenClaw CLI" :
           action == OC_RUNTIME_INSTALL ? "正在安装或修复 OpenClaw" : "正在更新 OpenClaw");
  int created = pthread_create(&g_thread, NULL, runtime_worker, NULL) == 0;
  if (created) {
    g_thread_valid = 1;
  }
  else {
    g_snapshot.phase = OC_RUNTIME_FAILED;
    snprintf(g_snapshot.detail, sizeof(g_snapshot.detail), "无法启动后台任务");
  }
  pthread_mutex_unlock(&g_lock);
  return created ? 0 : -1;
}

void oc_runtime_shutdown(void)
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
}
