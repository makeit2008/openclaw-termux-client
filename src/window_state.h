/* 原生窗口的位置与尺寸持久化。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_WINDOW_STATE_H
#define OC_WINDOW_STATE_H

typedef struct {
  int x;
  int y;
  int width;
  int height;
} OCWindowState;

/* 加载 $XDG_CONFIG_HOME/openclaw/native.json；失败时返回 0 并恢复默认值。 */
int oc_window_state_load(OCWindowState *state);

/* 原子写入配置，成功返回 0。 */
int oc_window_state_save(const OCWindowState *state);

#endif
