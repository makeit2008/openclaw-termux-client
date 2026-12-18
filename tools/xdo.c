/* 用 XTest 模拟输入：点击与按键，用于验证原生壳的事件响应。 */
#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/keysym.h>
#include <X11/extensions/XTest.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static Window find_named(Display *dpy, Window window, const char *needle, int depth) {
  char *name = NULL;
  if (XFetchName(dpy, window, &name) && name) {
    int match = strstr(name, needle) != NULL;
    if (match) { XFree(name); return window; }
    XFree(name);
  }
  if (depth <= 0) return 0;
  Window root, parent, *children = NULL;
  unsigned int count = 0;
  if (!XQueryTree(dpy, window, &root, &parent, &children, &count)) return 0;
  Window found = 0;
  for (unsigned int i = 0; i < count && !found; i++) {
    found = find_named(dpy, children[i], needle, depth - 1);
  }
  if (children) XFree(children);
  return found;
}

/* 让窗口获得焦点并挪到可见位置 */
static void focus(Display *dpy, Window w) {
  XRaiseWindow(dpy, w);
  XSetInputFocus(dpy, w, RevertToParent, CurrentTime);
  XFlush(dpy);
  usleep(120000);
}

static void click_at(Display *dpy, Window w, int x, int y) {
  int rx = x, ry = y;
  Window child;
  /* 窗口内坐标转成屏幕坐标（XTest 用的是根窗口坐标） */
  XTranslateCoordinates(dpy, w, RootWindow(dpy, DefaultScreen(dpy)), x, y, &rx, &ry, &child);
  XTestFakeMotionEvent(dpy, -1, rx, ry, CurrentTime);
  XFlush(dpy);
  usleep(60000);
  XTestFakeButtonEvent(dpy, 1, True, CurrentTime);
  XFlush(dpy);
  usleep(40000);
  XTestFakeButtonEvent(dpy, 1, False, CurrentTime);
  XFlush(dpy);
  usleep(150000);
}

static void drag_at(Display *dpy, Window w, int x1, int y1, int x2, int y2) {
  int sx = x1, sy = y1, ex = x2, ey = y2;
  Window child;
  Window root = RootWindow(dpy, DefaultScreen(dpy));
  XTranslateCoordinates(dpy, w, root, x1, y1, &sx, &sy, &child);
  XTranslateCoordinates(dpy, w, root, x2, y2, &ex, &ey, &child);
  XTestFakeMotionEvent(dpy, -1, sx, sy, CurrentTime);
  XTestFakeButtonEvent(dpy, 1, True, CurrentTime);
  XFlush(dpy);
  usleep(80000);
  for (int i = 1; i <= 12; i++) {
    XTestFakeMotionEvent(dpy, -1, sx + (ex - sx) * i / 12, sy + (ey - sy) * i / 12,
                         CurrentTime);
    XFlush(dpy);
    usleep(25000);
  }
  XTestFakeButtonEvent(dpy, 1, False, CurrentTime);
  XFlush(dpy);
  usleep(150000);
}

/* ASCII：用 keysym 找到键码再按。 */
static void type_ascii(Display *dpy, const char *s) {
  for (const char *p = s; *p; p++) {
    char name[2] = {*p, 0};
    KeySym ks = *p == ' ' ? XK_space : XStringToKeysym(name);
    if (ks == NoSymbol) continue;
    KeyCode kc = XKeysymToKeycode(dpy, ks);
    if (!kc) continue;
    int need_shift = (*p >= 'A' && *p <= 'Z');
    KeyCode shift = XKeysymToKeycode(dpy, XK_Shift_L);
    if (need_shift) XTestFakeKeyEvent(dpy, shift, True, CurrentTime);
    XTestFakeKeyEvent(dpy, kc, True, CurrentTime);
    XTestFakeKeyEvent(dpy, kc, False, CurrentTime);
    if (need_shift) XTestFakeKeyEvent(dpy, shift, False, CurrentTime);
    XFlush(dpy);
    usleep(40000);
  }
}

/* 中日韩：把一个空闲键码临时映射到目标 keysym，再按下（等价于输入法的做法）。 */
static void type_unicode(Display *dpy, unsigned int codepoint) {
  KeySym ks = (KeySym)codepoint;
  int min_kc, max_kc;
  XDisplayKeycodes(dpy, &min_kc, &max_kc);
  KeyCode kc = (KeyCode)(max_kc - 1); /* 借最后一个键码，测试完就还原 */
  KeySym old_syms[2] = {NoSymbol, NoSymbol};
  KeySym *map = XGetKeyboardMapping(dpy, kc, 1, &(int){0});
  if (map) { old_syms[0] = map[0]; old_syms[1] = map[1]; XFree(map); }

  KeySym new_syms[2] = {ks, ks};
  XChangeKeyboardMapping(dpy, kc, 2, new_syms, 1);
  XSync(dpy, False);
  usleep(150000);

  XTestFakeKeyEvent(dpy, kc, True, CurrentTime);
  XTestFakeKeyEvent(dpy, kc, False, CurrentTime);
  XFlush(dpy);
  usleep(150000);

  XChangeKeyboardMapping(dpy, kc, 2, old_syms, 1);
  XSync(dpy, False);
}

int main(int argc, char **argv) {
  const char *winname = "OpenClaw";
  if (argc < 2) {
    fprintf(stderr, "usage: xdo click X Y | xdo drag X1 Y1 X2 Y2 | xdo type TEXT | xdo utf8 CODEPOINT...\n");
    return 1;
  }
  Display *dpy = XOpenDisplay(NULL);
  if (!dpy) { fprintf(stderr, "no display\n"); return 2; }
  Window w = 0;
  const char *envwin = getenv("XSEND_WIN");
  if (envwin && *envwin) {
    w = (Window)strtoul(envwin, NULL, 0);
  }
  if (!w) {
    w = find_named(dpy, RootWindow(dpy, DefaultScreen(dpy)), winname, 4);
  }
  if (!w) { fprintf(stderr, "window not found\n"); return 3; }
  fprintf(stderr, "target 0x%lx\n", w);
  focus(dpy, w);

  if (strcmp(argv[1], "click") == 0 && argc >= 4) {
    click_at(dpy, w, atoi(argv[2]), atoi(argv[3]));
  }
  else if (strcmp(argv[1], "drag") == 0 && argc >= 6) {
    drag_at(dpy, w, atoi(argv[2]), atoi(argv[3]), atoi(argv[4]), atoi(argv[5]));
  }
  else if (strcmp(argv[1], "abclick") == 0 && argc >= 4) {
    /* 绝对屏幕坐标，不经过窗口换算 */
    XTestFakeMotionEvent(dpy, -1, atoi(argv[2]), atoi(argv[3]), CurrentTime);
    XFlush(dpy);
    usleep(60000);
    XTestFakeButtonEvent(dpy, 1, True, CurrentTime);
    XTestFakeButtonEvent(dpy, 1, False, CurrentTime);
    XFlush(dpy);
    usleep(150000);
  }
  else if (strcmp(argv[1], "type") == 0 && argc >= 3) {
    type_ascii(dpy, argv[2]);
  }
  else if (strcmp(argv[1], "utf8") == 0) {
    for (int i = 2; i < argc; i++) {
      type_unicode(dpy, (unsigned int)strtoul(argv[i], NULL, 16));
    }
  }
  XSync(dpy, False);
  XCloseDisplay(dpy);
  return 0;
}
