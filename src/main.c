/* OpenClaw 原生壳：BUI(C) + Blender 风格控件，不依赖 WebKit。
 *
 * 页面：聊天、设置。顶部状态条实时反映网关 /healthz、/readyz。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <string.h>

#include "BUI_kit.h"
#include "font.h"
#include "gateway.h"
#include "logbuf.h"
#include "theme.h"
#include "ui.h"
#include "window_state.h"

static int g_verbose;

#define OC_MIN_WIDTH 640
#define OC_MIN_HEIGHT 480

static BKWindow *g_win;
static BKNode *g_root;
static BKNode *g_title_bar;
static BKNode *g_title_label;
static BKNode *g_status_label;
static BKNode *g_gateway_label;
static BKNode *g_resize_grip;
static BKNode *g_chat_col;
static BKNode *g_input;
static BKNode *g_page_chat;
static BKNode *g_page_settings;
static BKNode *g_gw_field;
static BKNode *g_settings_note;
static BKNode *g_tab_chat;
static BKNode *g_tab_settings;
static BKNode *g_send;
static BKNode *g_minimize;
static BKNode *g_maximize;
static BKNode *g_close;

static OCWindowState g_window_state;
static OCWindowState g_saved_state;
static int g_maximized;
static int g_drag_kind; /* 1 移动，2 右下角缩放 */
static double g_drag_pointer_x;
static double g_drag_pointer_y;
static int g_drag_x;
static int g_drag_y;
static int g_drag_width;
static int g_drag_height;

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
  BK_set_str(g_maximize, "text", g_maximized ? "▣" : "□");
  BK_node_invalidate(g_maximize);
}

static int on_window_close(void *data, BKWindow *win)
{
  (void)data;
  (void)win;
  capture_window_state();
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

  /* 聊天要经 Node 桥接走网关 WebSocket 协议，桥接未接入前如实提示，不伪造回复。 */
  add_line("   · 未连接网关，消息未发送");
  oc_log("聊天输入被丢弃：桥接未接入");

  BK_set_str(g_input, "value", "");
  BK_node_invalidate(g_input);
}

static void show_page(int page)
{
  /* 页面切换用真实的增删：BUI 的 "visible" 只影响绘制，不参与 pack 布局。 */
  BKNode *want = page == 0 ? g_page_chat : g_page_settings;
  BKNode *other = page == 0 ? g_page_settings : g_page_chat;

  BK_node_remove(g_root, other);
  BK_node_remove(g_root, want);

  /* root 顺序：顶栏、标签栏、页面、底栏 —— 页面插在索引 2 */
  BK_node_add(g_root, want, 2);

  BK_geom_set_manager(want, BK_GEOM_PACK);
  BK_geom_set(want, "side", SIDE_TOP);
  BK_geom_set(want, "expand", 1);
  BK_geom_set(want, "fill", FILL_BOTH);

  BK_node_relayout(g_root);
}

static void refresh_status(void)
{
  const int health = oc_gw_health();
  const int ready = oc_gw_ready();
  const char *text;

  if (health == 1 && ready == 1) {
    text = "● 网关已连接";
  }
  else if (health == 1) {
    text = "● 网关运行中（未就绪）";
  }
  else if (health == 3) {
    text = "○ 网关未连接";
  }
  else {
    text = "○ 网关状态未知";
  }
  BK_set_str(g_status_label, "text", text);

  char host[128];
  int port = 18789;
  char spec[128];
  oc_gw_address(spec, sizeof(spec));
  oc_gw_split(spec, host, sizeof(host), &port);

  char buf[200];
  snprintf(buf, sizeof(buf), "网关 %s:%d", host, port);
  BK_set_str(g_gateway_label, "text", buf);

  BK_node_invalidate(g_status_label);
  BK_node_invalidate(g_gateway_label);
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
        if (width < OC_MIN_WIDTH) {
          width = OC_MIN_WIDTH;
        }
        if (height < OC_MIN_HEIGHT) {
          height = OC_MIN_HEIGHT;
        }
        BK_window_set_size(g_win, width, height);
      }
    }
  }
  else if (kind == BK_EV_RELEASE && g_drag_kind) {
    g_drag_kind = 0;
    capture_window_state();
  }
  else if (kind == BK_EV_CLICK) {
    if (node == g_send) {
      send_current();
    }
    else if (node == g_tab_chat) {
      show_page(0);
    }
    else if (node == g_tab_settings) {
      show_page(1);
    }
    else if (node == g_minimize) {
      BK_window_wm(g_win, "state", 1, 0);
    }
    else if (node == g_maximize) {
      toggle_maximize();
    }
    else if (node == g_close) {
      capture_window_state();
      BK_window_close(g_win);
    }
  }
  else if (kind == BK_EV_SUBMIT) {
    send_current();
  }
  else if (kind == BK_EV_CHANGE && node == g_gw_field) {
    const char *v = BK_get_str(g_gw_field, "value");
    if (v && *v) {
      oc_gw_set_address(v);
      BK_set_str(g_settings_note, "text", "已保存，正在重新探测…");
      BK_node_invalidate(g_settings_note);
    }
  }
}

static void on_timer(void *data, BKWindow *win, int id)
{
  (void)data;
  (void)id;
  refresh_status();
  capture_window_state();
  BK_window_timer(win, 1000);
}

static void build_ui(void)
{
  g_root = oc_frame(0);

  /* 自绘标题栏：拖动区域、状态与窗口控制。 */
  g_title_bar = oc_pack(g_root, oc_frame(4), SIDE_TOP, 0, FILL_X);
  BK_set_num(g_title_bar, "events", 1);
  g_title_label = oc_pack(g_title_bar, oc_label("OpenClaw"), SIDE_LEFT, 0, 0);
  BK_set_num(g_title_label, "events", 1);
  g_status_label = oc_pack(g_title_bar, oc_label("○ 网关状态未知"), SIDE_LEFT, 1, 0);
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

  /* 标签栏 */
  BKNode *tabs = oc_pack(g_root, oc_frame(6), SIDE_TOP, 0, FILL_X);
  g_tab_chat = oc_pack(tabs, oc_button("聊天", 88), SIDE_LEFT, 0, 0);
  g_tab_settings = oc_pack(tabs, oc_button("设置", 88), SIDE_LEFT, 0, 0);

  /* 聊天页 */
  g_page_chat = oc_pack(g_root, oc_frame(8), SIDE_TOP, 1, FILL_BOTH);
  g_chat_col = oc_pack(g_page_chat, BK_node_new("column"), SIDE_TOP, 1, FILL_BOTH);

  BKNode *input_row = oc_pack(g_page_chat, oc_frame(4), SIDE_TOP, 0, FILL_X);
  g_input = BK_node_new("text");
  BK_set_str(g_input, "value", "");
  oc_pack(input_row, g_input, SIDE_LEFT, 1, FILL_X);
  g_send = oc_pack(input_row, oc_button("发送", 88), SIDE_LEFT, 0, 0);

  /* 设置页 */
  g_page_settings = oc_pack(g_root, oc_frame(8), SIDE_TOP, 1, FILL_BOTH);
  oc_pack(g_page_settings, oc_label("网关地址（host:port）"), SIDE_TOP, 0, FILL_X);
  g_gw_field = BK_node_new("text");
  BK_set_str(g_gw_field, "value", OC_DEFAULT_GATEWAY);
  oc_pack(g_page_settings, g_gw_field, SIDE_TOP, 0, FILL_X);
  BK_geom_set(g_gw_field, "pady0", 4);

  g_settings_note =
      oc_pack(g_page_settings,
              oc_label("探测间隔 3 秒；/healthz 与 /readyz 都为 200 才算就绪"),
              SIDE_TOP, 0, FILL_X);

  /* 底栏右侧保留缩放握柄，无边框窗口仍可调整尺寸。 */
  BKNode *footer = oc_pack(g_root, oc_frame(0), SIDE_TOP, 0, FILL_X);
  g_gateway_label = oc_pack(footer, oc_label("网关 127.0.0.1:18789"), SIDE_LEFT, 1, FILL_X);
  BK_geom_set(g_gateway_label, "pady0", 6);
  BK_geom_set(g_gateway_label, "padx0", 8);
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

  oc_theme_apply();
  const int has_cjk = oc_font_load_cjk();
  BK_set_font_size(11.0f);

  build_ui();

  add_line("OpenClaw 原生壳 · BUI 渲染，不依赖 WebKit");
  add_line(has_cjk ? "中文字体已加载：Noto Sans CJK" : "警告：未找到中文字体，中文会显示为方块");
  oc_log("原生壳启动，中文字体=%d", has_cjk);

  BKContext *ctx = BK_context_new(g_root);
  BKHost host = {0};
  host.emit = on_event;
  BK_context_set_host(ctx, &host);

  show_page(0);
  oc_gw_start_probe();

  if (!BK_window_supported()) {
    fprintf(stderr, "没有可用的窗口系统（需要 X11）\n");
    return 1;
  }

  g_win = BK_window_new(ctx, "OpenClaw", g_window_state.width, g_window_state.height);
  if (!g_win) {
    fprintf(stderr, "窗口创建失败\n");
    return 1;
  }
  BK_window_wm(g_win, "override", 1, 0);
  BK_window_wm(g_win, "minsize", OC_MIN_WIDTH, OC_MIN_HEIGHT);
  if (restored) {
    BK_window_wm(g_win, "pos", g_window_state.x, g_window_state.y);
  }

  BKWindowCallbacks cb = {0};
  cb.on_timer = on_timer;
  cb.on_close = on_window_close;
  BK_window_set_callbacks(g_win, &cb);

  BK_window_show(g_win);
  if (restored) {
    /* XFWM 会在映射时重新摆放无边框窗口，显示后再恢复一次位置。 */
    BK_window_wm(g_win, "pos", g_window_state.x, g_window_state.y);
  }
  BK_window_timer(g_win, 500);
  BK_window_run();

  BK_window_free(g_win);
  BK_context_free(ctx);
  return 0;
}
