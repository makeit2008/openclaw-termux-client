/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ui.h"

BKNode *oc_pack_at(BKNode *parent, BKNode *child, int index, int side, int expand, int fill)
{
  BK_node_add(parent, child, index);
  BK_geom_set_manager(child, BK_GEOM_PACK);
  BK_geom_set(child, "side", side);
  BK_geom_set(child, "expand", expand);
  BK_geom_set(child, "fill", fill);
  return child;
}

BKNode *oc_pack(BKNode *parent, BKNode *child, int side, int expand, int fill)
{
  return oc_pack_at(parent, child, -1, side, expand, fill);
}

BKNode *oc_label(const char *text)
{
  BKNode *l = BK_node_new("label");
  BK_set_str(l, "text", text);
  return l;
}

BKNode *oc_button(const char *text, int width)
{
  BKNode *b = BK_node_new("button");
  BK_set_str(b, "text", text);
  if (width > 0) {
    BK_geom_set(b, "reqwidth", width);
  }
  return b;
}

BKNode *oc_frame(int padding)
{
  BKNode *f = BK_node_new("frame");
  BK_set_num(f, "padding", (double)padding);
  return f;
}
