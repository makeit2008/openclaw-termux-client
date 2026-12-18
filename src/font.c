/* Android 自带 Noto Sans CJK，直接读文件注册进 BUI，不依赖 fontconfig 路径。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "font.h"

#include <stdio.h>
#include <stdlib.h>

#include "BUI_kit.h"

int oc_font_load_cjk(void)
{
  static const char *const candidates[] = {
      "/system/fonts/NotoSansCJK-Regular.ttc",
      "/system/fonts/NotoSansSC-Regular.otf",
      "/system/fonts/NotoSansCJKsc-Regular.otf",
      "/data/data/com.termux/files/usr/share/fonts/TTF/NotoSansCJK-Regular.ttc",
      "/usr/share/fonts/noto-cjk/NotoSansCJK-Regular.ttc",
  };

  for (size_t i = 0; i < sizeof(candidates) / sizeof(candidates[0]); i++) {
    FILE *f = fopen(candidates[i], "rb");
    if (!f) {
      continue;
    }
    fseek(f, 0, SEEK_END);
    long len = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (len <= 0) {
      fclose(f);
      continue;
    }
    unsigned char *buf = (unsigned char *)malloc((size_t)len);
    if (!buf) {
      fclose(f);
      continue;
    }
    size_t got = fread(buf, 1, (size_t)len, f);
    fclose(f);
    if (got != (size_t)len) {
      free(buf);
      continue;
    }
    /* BUI 按 family/style 存字体数据；风格 0 = Regular。 */
    int ok = BUI_text_add_font(OC_FONT_FAMILY, 0, buf, (int)len);
    free(buf);
    if (ok) {
      BK_set_font(OC_FONT_FAMILY);
      return 1;
    }
  }
  return 0;
}
