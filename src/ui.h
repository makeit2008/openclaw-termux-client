/* 布局助手与控件工厂。BUI 的 pack 布局 side/fill 取值固定，集中在这里。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_UI_H
#define OC_UI_H

#include "BUI_kit.h"

/* pack 的 side：0 上、1 下、2 左、3 右 */
#define SIDE_TOP 0
#define SIDE_BOTTOM 1
#define SIDE_LEFT 2
#define SIDE_RIGHT 3

/* fill 是位掩码，不是方向：1 横向撑满，2 纵向撑满，3 两个方向 */
#define FILL_NONE 0
#define FILL_X 1
#define FILL_Y 2
#define FILL_BOTH 3

/* 加入父节点并设置 pack 布局。 */
BKNode *oc_pack(BKNode *parent, BKNode *child, int side, int expand, int fill);
BKNode *oc_pack_at(BKNode *parent, BKNode *child, int index, int side, int expand, int fill);

BKNode *oc_label(const char *text);
BKNode *oc_button(const char *text, int width);
BKNode *oc_frame(int padding);

#endif
