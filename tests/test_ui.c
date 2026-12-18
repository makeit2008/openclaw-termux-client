/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>

#include "ui.h"

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

int main(void)
{
  BKNode *root = oc_frame(0);
  BKNode *first = oc_pack(root, oc_label("first"), SIDE_TOP, 0, FILL_X);
  BKNode *last = oc_pack(root, oc_label("last"), SIDE_TOP, 0, FILL_X);
  BKNode *details = oc_frame(4);
  CHECK(oc_pack_at(root, details, 1, SIDE_TOP, 0, FILL_X) == details);
  CHECK(BK_node_parent(details) == root);
  CHECK(BK_node_child(root, 0) == first);
  CHECK(BK_node_child(root, 1) == details);
  CHECK(BK_node_child(root, 2) == last);
  CHECK(BK_geom_manager(details) == BK_GEOM_PACK);
  CHECK(BK_geom_get(details, "side") == SIDE_TOP);
  CHECK(BK_geom_get(details, "expand") == 0);
  CHECK(BK_geom_get(details, "fill") == FILL_X);
  BK_node_free(root);
  puts("ui: all tests passed");
  return 0;
}
