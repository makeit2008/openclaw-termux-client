/* 中文字体加载。BUI 默认字体没有中文字形，且只在 Linux 桌面目录找字体。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_FONT_H
#define OC_FONT_H

#define OC_FONT_FAMILY "OpenClaw CJK"

/* 找到系统 Noto CJK 并注册为 BUI 全局字体。成功返回 1。 */
int oc_font_load_cjk(void);

#endif
