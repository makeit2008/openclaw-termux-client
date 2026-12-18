/* 色值取自 apps/linux/ui/theme.css 的深色段，保持与 Web 版一致的观感。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "theme.h"

#include "BUI_kit.h"

void oc_theme_apply(void)
{
  /* JSON 加载器支持调色板别名；BK_theme_set_color 只接受具体控件键。 */
  static const char theme[] =
      "{"
      "\"name\":\"OpenClaw\","
      "\"themes\":[{"
      "\"name\":\"OpenClaw Dark\","
      "\"mode\":\"dark\","
      "\"colors\":{"
      "\"background\":\"#0e1015\","
      "\"foreground\":\"#bcbcc0\","
      "\"border\":\"#1e2028\","
      "\"accent.background\":\"#d13c3c\","
      "\"accent.foreground\":\"#ffffff\","
      "\"button.background\":\"#161920\","
      "\"button.text\":\"#f4f4f5\""
      "}}]}";

  BK_set_theme("dark");
  if (BK_theme_load_json(theme) > 0) {
    BK_set_theme("OpenClaw Dark");
  }
}
