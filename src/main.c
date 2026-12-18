/* OpenClaw 原生壳：BUI(C) + Blender 风格控件，不依赖 WebKit。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "BUI_kit.h"
#include "connection.h"
#include "font.h"
#include "gateway.h"
#include "logbuf.h"
#include "runtime_ui.h"
#include "ssh.h"
#include "theme.h"
#include "ui.h"
#include "window_state.h"

#define OC_MIN_WIDTH 640
#define OC_MIN_HEIGHT 480
#define OC_CREDENTIAL_MAX 1024

static int g_verbose;
static BKWindow *g_win;
static BKNode *g_root;
static BKNode *g_title_bar;
static BKNode *g_title_label;
static BKNode *g_status_label;
static BKNode *g_gateway_label;
static BKNode *g_footer_mode;
static BKNode *g_resize_grip;
static BKNode *g_minimize;
static BKNode *g_maximize;
static BKNode *g_close;
static BKNode *g_tab_panel;
static BKNode *g_tab_chat;
static BKNode *g_tab_setup;

static BKNode *g_current_page;
static BKNode *g_page_welcome;
static BKNode *g_page_setup;
static BKNode *g_page_panel;
static BKNode *g_page_chat;
static BKNode *g_welcome_continue;

static BKNode *g_setup_title;
static BKNode *g_setup_local;
static BKNode *g_setup_remote;
static BKNode *g_local_details;
static BKNode *g_remote_details;
static BKNode *g_transport_dropdown;
static BKNode *g_direct_fields;
static BKNode *g_ssh_fields;
static BKNode *g_url_field;
static BKNode *g_ssh_field;
static BKNode *g_port_field;
static BKNode *g_auth_dropdown;
static BKNode *g_credential_field;
static BKNode *g_reveal_credential;
static BKNode *g_credential_hint;
static BKNode *g_setup_feedback;
static BKNode *g_setup_back;
static BKNode *g_setup_progress;
static BKNode *g_setup_continue;

static BKNode *g_panel_eyebrow;
static BKNode *g_panel_title;
static BKNode *g_panel_description;
static BKNode *g_panel_activity;
static BKNode *g_panel_primary;
static BKNode *g_panel_edit;
static BKNode *g_panel_chat;

static BKNode *g_chat_col;
static BKNode *g_input;
static BKNode *g_send;

static OCRuntimeUI g_runtime_ui;
static OCConnectionConfig g_connection;
static OCConnectionConfig g_draft;
static char g_credential[OC_CREDENTIAL_MAX];
static int g_editing_connection;
static int g_reveal_secret;

static OCWindowState g_window_state;
static OCWindowState g_saved_state;
static int g_maximized;
static int g_drag_kind;
static double g_drag_pointer_x;
static double g_drag_pointer_y;
static int g_drag_x;
static int g_drag_y;
static int g_drag_width;
static int g_drag_height;

static void set_text(BKNode *node, const char *text)
{
  BK_set_str(node, "text", text);
  BK_node_invalidate(node);
}

static BKNode *text_field(const char *value, const char *placeholder, int secret)
{
  BKNode *field = BK_node_new("text");
  BK_set_str(field, "value", value);
  BK_set_str(field, "placeholder", placeholder);
  if (secret) {
    BK_set_str(field, "mask", "*");
  }
  return field;
}

static void clear_secret(void)
{
  volatile unsigned char *p = (volatile unsigned char *)g_credential;
  for (size_t i = 0; i < sizeof(g_credential); i++) {
    p[i] = 0;
  }
}

static int probe_supported(void)
{
  return g_connection.mode == OC_CONNECTION_LOCAL ||
         (g_connection.transport == OC_TRANSPORT_DIRECT &&
          strncmp(g_connection.url, "ws://", 5) == 0) ||
         (g_connection.mode == OC_CONNECTION_REMOTE &&
          g_connection.transport == OC_TRANSPORT_SSH);
}

static void configure_probe(void)
{
  if (!g_connection.configured || !probe_supported()) {
    return;
  }
  char address[600];
  if (g_connection.mode == OC_CONNECTION_REMOTE &&
      g_connection.transport == OC_TRANSPORT_SSH) {
    oc_ssh_stop();
    if (oc_ssh_start(g_connection.ssh_target, g_connection.remote_port) == 0) {
      OCSSHSnapshot snapshot;
      oc_ssh_snapshot(&snapshot);
      snprintf(address, sizeof(address), "127.0.0.1:%d", snapshot.local_port);
      oc_gw_set_address(address);
    }
    return;
  }
  if (oc_connection_display_address(&g_connection, address, sizeof(address)) == 0) {
    oc_gw_set_address(address);
  }
}

static void capture_window_state(void)
{
  if (!g_win || !BK_window_is_open(g_win)) {
    return;
  }
  if (!g_maximized && !g_drag_kind) {
    double x, y;
    double scale = 1.0, ignored;
    int width, height;
    if (BK_window_wm_get(g_win, "pos", &x, &y)) {
      g_window_state.x = (int)x;
      g_window_state.y = (int)y;
    }
    BK_window_get_size(g_win, &width, &height);
    BK_window_wm_get(g_win, "scale", &scale, &ignored);
    if (scale <= 0.0) {
      scale = 1.0;
    }
    g_window_state.width = (int)(width / scale + 0.5);
    g_window_state.height = (int)(height / scale + 0.5);
  }
  if (memcmp(&g_window_state, &g_saved_state, sizeof(g_window_state)) != 0) {
    if (oc_window_state_save(&g_window_state) == 0) {
      g_saved_state = g_window_state;
    }
    else {
      oc_log("窗口状态保存失败");
    }
  }
}

static void start_window_drag(int kind)
{
  double scale = 1.0, ignored;
  double x, y;
  if (!BK_window_wm_get(g_win, "pos", &x, &y)) {
    x = g_window_state.x;
    y = g_window_state.y;
  }
  g_drag_x = (int)x;
  g_drag_y = (int)y;
  BK_window_wm_get(g_win, "pointer", &g_drag_pointer_x, &g_drag_pointer_y);
  BK_window_wm_get(g_win, "scale", &scale, &ignored);
  if (scale <= 0.0) {
    scale = 1.0;
  }
  int width, height;
  BK_window_get_size(g_win, &width, &height);
  g_drag_width = (int)(width / scale + 0.5);
  g_drag_height = (int)(height / scale + 0.5);
  g_drag_kind = kind;
}

static void toggle_maximize(void)
{
  g_maximized = !g_maximized;
  BK_window_wm(g_win, "state", g_maximized ? 3 : 0, 0);
  set_text(g_maximize, g_maximized ? "▣" : "□");
}

static int on_window_close(void *data, BKWindow *win)
{
  (void)data;
  (void)win;
  capture_window_state();
  oc_ssh_stop();
  oc_runtime_shutdown();
  clear_secret();
  return 1;
}

static void add_line(const char *text)
{
  BKNode *line = oc_label(text);
  oc_pack(g_chat_col, line, SIDE_TOP, 0, FILL_X);
  BK_geom_set(line, "pady0", 4);
  BK_node_relayout(g_root);
}

static void send_current(void)
{
  const char *text = BK_get_str(g_input, "value");
  if (!text || !*text) {
    return;
  }
  char line[1024];
  snprintf(line, sizeof(line), "你：%s", text);
  add_line(line);
  add_line("   · 安全聊天会话尚未建立，消息未发送");
  oc_log("聊天输入被丢弃：桥接未接入");
  BK_set_str(g_input, "value", "");
  BK_node_invalidate(g_input);
}

static void show_page(BKNode *page)
{
  if (g_current_page) {
    BK_node_remove(g_root, g_current_page);
  }
  g_current_page = page;
  oc_pack_at(g_root, page, 2, SIDE_TOP, 1, FILL_BOTH);
  BK_node_relayout(g_root);
}

static void refresh_status(void)
{
  char address[600];
  if (oc_connection_display_address(&g_connection, address, sizeof(address)) != 0) {
    snprintf(address, sizeof(address), "尚未配置");
  }
  char footer[700];
  snprintf(footer, sizeof(footer), "网关 %s", address);
  set_text(g_gateway_label, footer);
  set_text(g_footer_mode, g_connection.mode == OC_CONNECTION_REMOTE ? "REMOTE · NATIVE"
                                                                    : "LOCAL · NATIVE");

  if (!g_connection.configured) {
    set_text(g_status_label, "○ 尚未配置网关");
    set_text(g_panel_eyebrow, "DESKTOP COMPANION");
    set_text(g_panel_title, "连接到你的 OpenClaw");
    set_text(g_panel_description, "先选择本机或远程网关，再检查连接状态。");
    set_text(g_panel_activity, "等待完成连接设置");
    return;
  }

  char description[720];
  snprintf(description, sizeof(description), "%s · %s",
           g_connection.mode == OC_CONNECTION_LOCAL ? "本机网关" : "远程网关", address);
  set_text(g_panel_description, description);

  if (g_connection.mode == OC_CONNECTION_REMOTE &&
      g_connection.transport == OC_TRANSPORT_SSH) {
    OCSSHSnapshot ssh;
    oc_ssh_snapshot(&ssh);
    if (ssh.active) {
      snprintf(description, sizeof(description), "SSH 本地转发：127.0.0.1:%d → 远程端口 %d",
               ssh.local_port, g_connection.remote_port);
      set_text(g_panel_description, description);
    }
    const int health = oc_gw_health();
    const int ready = oc_gw_ready();
    if (ssh.active && health == 1 && ready == 1) {
      set_text(g_status_label, "● SSH 网关已就绪");
      set_text(g_panel_eyebrow, "SSH GATEWAY READY");
      set_text(g_panel_title, "OpenClaw 已通过 SSH 连接");
      set_text(g_panel_activity, "本地转发的健康与就绪检查均通过；聊天安全会话尚未建立");
    }
    else if (ssh.active) {
      set_text(g_status_label, "◌ SSH 隧道已启动");
      set_text(g_panel_eyebrow, "SSH CONNECTING");
      set_text(g_panel_title, "正在检查 SSH 本地转发");
      set_text(g_panel_activity, health == 1 ? "网关已响应，正在等待就绪状态"
                                             : "SSH 进程运行中，等待网关健康检查通过");
    }
    else if (ssh.phase == OC_SSH_FAILED) {
      set_text(g_status_label, "○ SSH 连接失败");
      set_text(g_panel_eyebrow, "SSH CONNECTION FAILED");
      set_text(g_panel_title, "无法建立 SSH 隧道");
      set_text(g_panel_activity, ssh.detail);
    }
    else {
      set_text(g_status_label, "○ SSH 隧道未启动");
      set_text(g_panel_eyebrow, "SSH DISCONNECTED");
      set_text(g_panel_title, "启动 SSH 隧道以连接网关");
      set_text(g_panel_activity, ssh.detail);
    }
    set_text(g_panel_primary, ssh.active ? "重新检查" : "重试 SSH");
    return;
  }

  if (!probe_supported()) {
    set_text(g_status_label, "○ 安全会话尚未建立");
    set_text(g_panel_eyebrow, "CONNECTION SAVED");
    set_text(g_panel_title, "远程连接已配置");
    set_text(g_panel_activity, g_connection.transport == OC_TRANSPORT_SSH
                                   ? "SSH 隧道尚未建立，请检查连接设置"
                                   : "TLS 安全会话尚未建立，请检查连接设置");
    set_text(g_panel_primary, "查看连接设置");
    return;
  }

  const int health = oc_gw_health();
  const int ready = oc_gw_ready();
  if (health == 1 && ready == 1) {
    set_text(g_status_label, "● 网关已就绪");
    set_text(g_panel_eyebrow, "GATEWAY READY");
    set_text(g_panel_title, "OpenClaw 已就绪");
    set_text(g_panel_activity, "/healthz 与 /readyz 均通过；聊天安全会话尚未建立");
  }
  else if (health == 1) {
    set_text(g_status_label, "● 网关运行中");
    set_text(g_panel_eyebrow, "GATEWAY RUNNING");
    set_text(g_panel_title, "网关尚未就绪");
    set_text(g_panel_activity, "健康检查已通过，正在等待就绪状态");
  }
  else if (health == 3 || health == 2) {
    set_text(g_status_label, "○ 无法连接网关");
    set_text(g_panel_eyebrow, "CONNECTION FAILED");
    set_text(g_panel_title, "无法连接到网关");
    set_text(g_panel_activity, "检查地址、端口和网关服务，然后重新检查");
  }
  else {
    set_text(g_status_label, "◌ 正在检查网关");
    set_text(g_panel_eyebrow, "CONNECTING");
    set_text(g_panel_title, "正在检查 OpenClaw 网关");
    set_text(g_panel_activity, "每 3 秒检查一次健康与就绪状态");
  }
  set_text(g_panel_primary, "重新检查");
}

static void sync_setup(void)
{
  const int remote = g_draft.mode == OC_CONNECTION_REMOTE;
  set_text(g_setup_title, remote ? "连接另一台电脑上的网关" : "使用这台电脑上的网关");
  set_text(g_setup_local, !remote ? "● 本机（推荐）" : "○ 本机（推荐）");
  set_text(g_setup_remote, remote ? "● 远程网关" : "○ 远程网关");
  set_text(g_setup_progress, g_editing_connection ? "编辑连接" : "第 2 步 / 共 2 步");
  set_text(g_footer_mode, remote ? "REMOTE · NATIVE" : "LOCAL · NATIVE");
  set_text(g_setup_continue, remote ? "保存并检查连接" : "继续使用本机网关");
  set_text(g_setup_feedback, "");

  BKNode *details = remote ? g_remote_details : g_local_details;
  BKNode *other = remote ? g_local_details : g_remote_details;
  if (BK_node_parent(other) == g_page_setup) {
    BK_node_remove(g_page_setup, other);
  }
  if (BK_node_parent(details) != g_page_setup) {
    oc_pack_at(g_page_setup, details, 2, SIDE_TOP, 0, FILL_X);
  }

  if (remote) {
    const int ssh = g_draft.transport == OC_TRANSPORT_SSH;
    BKNode *fields = ssh ? g_ssh_fields : g_direct_fields;
    BKNode *hidden = ssh ? g_direct_fields : g_ssh_fields;
    if (BK_node_parent(hidden) == g_remote_details) {
      BK_node_remove(g_remote_details, hidden);
    }
    if (BK_node_parent(fields) != g_remote_details) {
      oc_pack_at(g_remote_details, fields, 2, SIDE_TOP, 0, FILL_X);
    }
    BK_set_num(g_transport_dropdown, "value", g_draft.transport);
    BK_set_num(g_auth_dropdown, "value", g_draft.auth);
    set_text(g_credential_hint, g_editing_connection
                                    ? "凭据仅保留在本次进程内；留空表示不修改。"
                                    : "凭据仅保留在本次进程内，不写入配置或日志。");
  }
  BK_node_relayout(g_root);
}

static void show_setup(int editing)
{
  g_editing_connection = editing;
  g_draft = g_connection;
  g_reveal_secret = 0;
  BK_set_str(g_url_field, "value", g_draft.url);
  BK_set_str(g_ssh_field, "value", g_draft.ssh_target);
  char port[16];
  snprintf(port, sizeof(port), "%d", g_draft.remote_port);
  BK_set_str(g_port_field, "value", port);
  BK_set_str(g_credential_field, "value", "");
  BK_set_str(g_credential_field, "mask", "*");
  set_text(g_reveal_credential, "显示");
  sync_setup();
  show_page(g_page_setup);
}

static void save_connection(void)
{
  snprintf(g_draft.url, sizeof(g_draft.url), "%s", BK_get_str(g_url_field, "value"));
  snprintf(g_draft.ssh_target, sizeof(g_draft.ssh_target), "%s",
           BK_get_str(g_ssh_field, "value"));
  const char *port_text = BK_get_str(g_port_field, "value");
  g_draft.remote_port = oc_connection_parse_port(port_text);
  g_draft.configured = 1;

  char error[200];
  if (oc_connection_validate(&g_draft, error, sizeof(error)) != 0) {
    set_text(g_setup_feedback, error);
    return;
  }
  if (oc_connection_save(&g_draft) != 0) {
    set_text(g_setup_feedback, "无法保存连接配置，请检查配置目录权限。");
    oc_log("连接配置保存失败");
    return;
  }

  if (g_draft.mode == OC_CONNECTION_REMOTE) {
    const char *secret = BK_get_str(g_credential_field, "value");
    if (secret && *secret) {
      clear_secret();
      snprintf(g_credential, sizeof(g_credential), "%s", secret);
    }
    BK_set_str(g_credential_field, "value", "");
  }
  else {
    clear_secret();
  }

  g_connection = g_draft;
  configure_probe();
  oc_log("连接配置已保存：mode=%d transport=%d auth=%d", g_connection.mode,
         g_connection.transport, g_connection.auth);
  g_editing_connection = 0;
  show_page(g_page_panel);
  refresh_status();
}

static void on_event(void *data, BKNode *node, int kind, void *ref, double a, double b)
{
  (void)data;
  (void)ref;
  if (g_verbose) {
    int rect[4] = {0};
    if (node) {
      BK_node_rect(node, rect);
    }
    fprintf(stderr, "[ev] kind=%d node=%s rect=%d,%d,%d,%d at=%.0f,%.0f\n", kind,
            node ? (BK_node_type(node) ? BK_node_type(node) : "?") : "null",
            rect[0], rect[1], rect[2], rect[3], a, b);
  }

  const int title_node = node == g_title_bar || node == g_title_label || node == g_status_label;
  if (kind == BK_EV_PRESS && (title_node || node == g_resize_grip)) {
    start_window_drag(node == g_resize_grip ? 2 : 1);
  }
  else if (kind == BK_EV_DOUBLE && title_node) {
    toggle_maximize();
  }
  else if (kind == BK_EV_MOTION && g_drag_kind) {
    double px, py;
    if (BK_window_wm_get(g_win, "pointer", &px, &py)) {
      if (g_drag_kind == 1) {
        BK_window_wm(g_win, "pos", g_drag_x + (int)(px - g_drag_pointer_x),
                     g_drag_y + (int)(py - g_drag_pointer_y));
      }
      else {
        double scale = 1.0, ignored;
        BK_window_wm_get(g_win, "scale", &scale, &ignored);
        if (scale <= 0.0) {
          scale = 1.0;
        }
        int width = g_drag_width + (int)((px - g_drag_pointer_x) / scale);
        int height = g_drag_height + (int)((py - g_drag_pointer_y) / scale);
        if (width < OC_MIN_WIDTH) width = OC_MIN_WIDTH;
        if (height < OC_MIN_HEIGHT) height = OC_MIN_HEIGHT;
        BK_window_set_size(g_win, width, height);
      }
    }
  }
  else if (kind == BK_EV_RELEASE && g_drag_kind) {
    g_drag_kind = 0;
    capture_window_state();
  }
  else if (kind == BK_EV_CHANGE && node == g_transport_dropdown) {
    g_draft.transport = (int)BK_get_num(g_transport_dropdown, "value");
    sync_setup();
  }
  else if (kind == BK_EV_CHANGE && node == g_auth_dropdown) {
    g_draft.auth = (int)BK_get_num(g_auth_dropdown, "value");
    BK_set_str(g_credential_field, "value", "");
  }
  else if (kind == BK_EV_CLICK) {
    if (node == g_send) {
      send_current();
    }
    else if (node == g_welcome_continue) {
      show_setup(0);
    }
    else if (node == g_setup_local || node == g_setup_remote) {
      g_draft.mode = node == g_setup_remote ? OC_CONNECTION_REMOTE : OC_CONNECTION_LOCAL;
      sync_setup();
    }
    else if (node == g_setup_continue) {
      save_connection();
    }
    else if (node == g_setup_back) {
      show_page(g_connection.configured ? g_page_panel : g_page_welcome);
      refresh_status();
    }
    else if (node == g_reveal_credential) {
      g_reveal_secret = !g_reveal_secret;
      BK_set_str(g_credential_field, "mask", g_reveal_secret ? "" : "*");
      set_text(g_reveal_credential, g_reveal_secret ? "隐藏" : "显示");
    }
    else if (node == g_panel_edit || node == g_tab_setup) {
      show_setup(g_connection.configured);
    }
    else if (node == g_panel_chat || node == g_tab_chat) {
      show_page(g_page_chat);
    }
    else if (node == g_tab_panel) {
      show_page(g_connection.configured ? g_page_panel : g_page_welcome);
      refresh_status();
    }
    else if (node == g_runtime_ui.install || node == g_runtime_ui.update) {
      OCRuntimeAction action = node == g_runtime_ui.install ? OC_RUNTIME_INSTALL : OC_RUNTIME_UPDATE;
      OCInstallChannel channel = (OCInstallChannel)BK_get_num(g_runtime_ui.channel, "value");
      if (oc_runtime_start(action, channel) == 0) {
        OCRuntimeSnapshot snapshot;
        oc_runtime_snapshot(&snapshot);
        oc_runtime_ui_sync(&g_runtime_ui, &snapshot);
      }
    }
    else if (node == g_panel_primary) {
      if (g_connection.mode == OC_CONNECTION_REMOTE &&
          g_connection.transport == OC_TRANSPORT_SSH) {
        OCSSHSnapshot snapshot;
        oc_ssh_snapshot(&snapshot);
        if (!snapshot.active) {
          configure_probe();
        }
        refresh_status();
      }
      else if (probe_supported()) {
        refresh_status();
      }
      else {
        show_setup(1);
      }
    }
    else if (node == g_minimize) {
      BK_window_wm(g_win, "state", 1, 0);
    }
    else if (node == g_maximize) {
      toggle_maximize();
    }
    else if (node == g_close) {
      capture_window_state();
      oc_runtime_shutdown();
      clear_secret();
      BK_window_close(g_win);
    }
  }
  else if (kind == BK_EV_SUBMIT) {
    if (node == g_input) {
      send_current();
    }
    else if (node == g_url_field || node == g_ssh_field || node == g_port_field ||
             node == g_credential_field) {
      save_connection();
    }
  }
}

static void on_timer(void *data, BKWindow *win, int id)
{
  (void)data;
  (void)id;
  refresh_status();
  OCRuntimeSnapshot snapshot;
  oc_runtime_snapshot(&snapshot);
  oc_runtime_ui_sync(&g_runtime_ui, &snapshot);
  capture_window_state();
  BK_window_timer(win, 1000);
}

static void build_welcome(void)
{
  g_page_welcome = oc_frame(14);
  oc_pack(g_page_welcome, oc_label("DESKTOP COMPANION"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome, oc_label("你的 AI 助手，由你掌控"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome,
          oc_label("原生 Linux / Termux 客户端，不依赖 WebKit。"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome, oc_label("✦  提问、创作与自动化"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome, oc_label("◉  在你选择的位置运行与聊天"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome, oc_label("◇  权限与工具始终由你控制"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_page_welcome,
          oc_label("只连接你信任的网关；敏感凭据不会写入连接配置。"), SIDE_TOP, 0, FILL_X);
  g_welcome_continue = oc_pack(g_page_welcome, oc_button("开始使用", 160), SIDE_TOP, 0, 0);
}

static void build_setup(void)
{
  g_page_setup = oc_frame(8);
  g_setup_title = oc_pack(g_page_setup, oc_label("使用这台电脑上的网关"), SIDE_TOP, 0, FILL_X);

  BKNode *choices = oc_pack(g_page_setup, oc_frame(4), SIDE_TOP, 0, FILL_X);
  g_setup_local = oc_pack(choices, oc_button("● 本机（推荐）", 180), SIDE_LEFT, 1, FILL_X);
  g_setup_remote = oc_pack(choices, oc_button("○ 远程网关", 180), SIDE_LEFT, 1, FILL_X);

  g_local_details = oc_frame(8);
  oc_pack(g_local_details, oc_label("本机连接"), SIDE_TOP, 0, FILL_X);
  oc_pack(g_local_details, oc_label("仅监听本机，安装与启动由原生客户端管理。"),
          SIDE_TOP, 0, FILL_X);
  oc_pack(g_local_details, oc_label("网关地址：127.0.0.1:18789"), SIDE_TOP, 0, FILL_X);

  g_remote_details = oc_frame(4);
  oc_pack(g_remote_details, oc_label("连接方式"), SIDE_TOP, 0, FILL_X);
  g_transport_dropdown = BK_node_new("dropdown");
  const char *transports[] = {"网关 URL（直连）", "SSH 隧道"};
  BK_set_strs(g_transport_dropdown, "items", transports, 2);
  oc_pack(g_remote_details, g_transport_dropdown, SIDE_TOP, 0, FILL_X);

  g_direct_fields = oc_frame(2);
  oc_pack(g_direct_fields, oc_label("Gateway URL"), SIDE_TOP, 0, FILL_X);
  g_url_field = text_field("", "https://gateway.example.ts.net", 0);
  oc_pack(g_direct_fields, g_url_field, SIDE_TOP, 0, FILL_X);

  g_ssh_fields = oc_frame(2);
  oc_pack(g_ssh_fields, oc_label("SSH 目标（user@host[:port]）"), SIDE_TOP, 0, FILL_X);
  g_ssh_field = text_field("", "operator@gateway.example.com", 0);
  oc_pack(g_ssh_fields, g_ssh_field, SIDE_TOP, 0, FILL_X);
  oc_pack(g_ssh_fields, oc_label("远程网关端口"), SIDE_TOP, 0, FILL_X);
  g_port_field = text_field("18789", "18789", 0);
  oc_pack(g_ssh_fields, g_port_field, SIDE_TOP, 0, FILL_X);

  oc_pack(g_remote_details, oc_label("身份认证"), SIDE_TOP, 0, FILL_X);
  BKNode *auth_row = oc_pack(g_remote_details, oc_frame(3), SIDE_TOP, 0, FILL_X);
  g_auth_dropdown = BK_node_new("dropdown");
  const char *auth_methods[] = {"Token", "Password"};
  BK_set_strs(g_auth_dropdown, "items", auth_methods, 2);
  oc_pack(auth_row, g_auth_dropdown, SIDE_LEFT, 0, 0);
  g_credential_field = text_field("", "可选凭据", 1);
  oc_pack(auth_row, g_credential_field, SIDE_LEFT, 1, FILL_X);
  g_reveal_credential = oc_pack(auth_row, oc_button("显示", 56), SIDE_LEFT, 0, 0);
  g_credential_hint = oc_pack(g_remote_details,
                              oc_label("凭据仅保留在本次进程内，不写入配置或日志。"),
                              SIDE_TOP, 0, FILL_X);

  g_setup_feedback = oc_pack(g_page_setup, oc_label(""), SIDE_TOP, 0, FILL_X);
  BKNode *navigation = oc_pack(g_page_setup, oc_frame(4), SIDE_TOP, 0, FILL_X);
  g_setup_back = oc_pack(navigation, oc_button("返回", 88), SIDE_LEFT, 0, 0);
  g_setup_progress = oc_pack(navigation, oc_label("第 2 步 / 共 2 步"), SIDE_LEFT, 1, 0);
  g_setup_continue = oc_pack(navigation, oc_button("继续使用本机网关", 190), SIDE_RIGHT, 0, 0);
}

static void build_panel(void)
{
  g_page_panel = oc_frame(14);
  g_panel_eyebrow = oc_pack(g_page_panel, oc_label("DESKTOP COMPANION"), SIDE_TOP, 0, FILL_X);
  g_panel_title = oc_pack(g_page_panel, oc_label("连接到你的 OpenClaw"), SIDE_TOP, 0, FILL_X);
  g_panel_description = oc_pack(g_page_panel, oc_label("等待连接设置"), SIDE_TOP, 0, FILL_X);
  g_panel_activity = oc_pack(g_page_panel, oc_label("◌ 正在检查"), SIDE_TOP, 0, FILL_X);
  BKNode *actions = oc_pack(g_page_panel, oc_frame(4), SIDE_TOP, 0, FILL_X);
  g_panel_primary = oc_pack(actions, oc_button("重新检查", 130), SIDE_LEFT, 0, 0);
  g_panel_edit = oc_pack(actions, oc_button("编辑连接", 130), SIDE_LEFT, 0, 0);
  g_panel_chat = oc_pack(actions, oc_button("打开聊天", 130), SIDE_LEFT, 0, 0);
  oc_runtime_ui_build(&g_runtime_ui, g_page_panel);
}

static void build_chat(void)
{
  g_page_chat = oc_frame(8);
  g_chat_col = oc_pack(g_page_chat, BK_node_new("column"), SIDE_TOP, 1, FILL_BOTH);
  BKNode *input_row = oc_pack(g_page_chat, oc_frame(4), SIDE_TOP, 0, FILL_X);
  g_input = text_field("", "输入消息", 0);
  oc_pack(input_row, g_input, SIDE_LEFT, 1, FILL_X);
  g_send = oc_pack(input_row, oc_button("发送", 88), SIDE_LEFT, 0, 0);
}

static void build_ui(void)
{
  g_root = oc_frame(0);
  g_title_bar = oc_pack(g_root, oc_frame(4), SIDE_TOP, 0, FILL_X);
  BK_set_num(g_title_bar, "events", 1);
  g_title_label = oc_pack(g_title_bar, oc_label("OpenClaw"), SIDE_LEFT, 0, 0);
  BK_set_num(g_title_label, "events", 1);
  g_status_label = oc_pack(g_title_bar, oc_label("○ 尚未配置网关"), SIDE_LEFT, 1, 0);
  BK_set_num(g_status_label, "events", 1);
  g_close = oc_pack(g_title_bar, oc_button("×", 46), SIDE_RIGHT, 0, 0);
  g_maximize = oc_pack(g_title_bar, oc_button("□", 46), SIDE_RIGHT, 0, 0);
  g_minimize = oc_pack(g_title_bar, oc_button("—", 46), SIDE_RIGHT, 0, 0);
  BK_geom_set(g_close, "reqheight", 32);
  BK_geom_set(g_maximize, "reqheight", 32);
  BK_geom_set(g_minimize, "reqheight", 32);
  BK_set_str(g_close, "desc", "关闭窗口");
  BK_set_str(g_maximize, "desc", "最大化 / 还原");
  BK_set_str(g_minimize, "desc", "最小化");

  BKNode *tabs = oc_pack(g_root, oc_frame(6), SIDE_TOP, 0, FILL_X);
  g_tab_panel = oc_pack(tabs, oc_button("状态", 88), SIDE_LEFT, 0, 0);
  g_tab_chat = oc_pack(tabs, oc_button("聊天", 88), SIDE_LEFT, 0, 0);
  g_tab_setup = oc_pack(tabs, oc_button("连接", 88), SIDE_LEFT, 0, 0);

  build_welcome();
  build_setup();
  build_panel();
  build_chat();

  BKNode *footer = oc_pack(g_root, oc_frame(0), SIDE_TOP, 0, FILL_X);
  g_gateway_label = oc_pack(footer, oc_label("网关 尚未配置"), SIDE_LEFT, 1, FILL_X);
  BK_geom_set(g_gateway_label, "pady0", 6);
  BK_geom_set(g_gateway_label, "padx0", 8);
  g_footer_mode = oc_pack(footer, oc_label("LOCAL · NATIVE"), SIDE_RIGHT, 0, 0);
  g_resize_grip = oc_pack(footer, oc_label("◢"), SIDE_RIGHT, 0, 0);
  BK_set_num(g_resize_grip, "events", 1);
  BK_set_str(g_resize_grip, "desc", "拖动调整窗口大小");
  BK_geom_set(g_resize_grip, "reqwidth", 24);
}

int main(int argc, char **argv)
{
  for (int i = 1; i < argc; i++) {
    if (strcmp(argv[i], "--verbose") == 0 || strcmp(argv[i], "-v") == 0) {
      g_verbose = 1;
    }
  }

  const int restored = oc_window_state_load(&g_window_state);
  g_saved_state = g_window_state;
  oc_connection_load(&g_connection);
  oc_runtime_init();
  oc_ssh_init();
  oc_theme_apply();
  const int has_cjk = oc_font_load_cjk();
  BK_set_font_size(11.0f);
  build_ui();
  add_line("OpenClaw 原生壳 · BUI 渲染，不依赖 WebKit");
  add_line(has_cjk ? "中文字体已加载：Noto Sans CJK" : "警告：未找到中文字体");
  oc_log("原生壳启动，中文字体=%d", has_cjk);

  BKContext *ctx = BK_context_new(g_root);
  BKHost host = {0};
  host.emit = on_event;
  BK_context_set_host(ctx, &host);
  show_page(g_connection.configured ? g_page_panel : g_page_welcome);
  configure_probe();
  refresh_status();
  oc_gw_start_probe();

  if (!BK_window_supported()) {
    fprintf(stderr, "没有可用的窗口系统（需要 X11）\n");
    clear_secret();
    return 1;
  }
  g_win = BK_window_new(ctx, "OpenClaw", g_window_state.width, g_window_state.height);
  if (!g_win) {
    fprintf(stderr, "窗口创建失败\n");
    clear_secret();
    return 1;
  }
  BK_window_wm(g_win, "override", 1, 0);
  BK_window_wm(g_win, "minsize", OC_MIN_WIDTH, OC_MIN_HEIGHT);
  if (restored) {
    BK_window_wm(g_win, "pos", g_window_state.x, g_window_state.y);
  }

  oc_runtime_start(OC_RUNTIME_DETECT, OC_CHANNEL_STABLE);
  OCRuntimeSnapshot runtime_snapshot;
  oc_runtime_snapshot(&runtime_snapshot);
  oc_runtime_ui_sync(&g_runtime_ui, &runtime_snapshot);

  BKWindowCallbacks cb = {0};
  cb.on_timer = on_timer;
  cb.on_close = on_window_close;
  BK_window_set_callbacks(g_win, &cb);
  BK_window_show(g_win);
  if (restored) {
    BK_window_wm(g_win, "pos", g_window_state.x, g_window_state.y);
  }
  BK_window_timer(g_win, 500);
  BK_window_run();

  oc_ssh_stop();
  oc_runtime_shutdown();
  clear_secret();
  BK_window_free(g_win);
  BK_context_free(ctx);
  return 0;
}
