/* 子进程执行与逐行输出。argv 直接 exec，不经过 shell 拼接。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#ifndef OC_PROCESS_H
#define OC_PROCESS_H

typedef void (*OCProcessLineFn)(void *userdata, const char *stream, const char *line);
typedef int (*OCProcessCancelFn)(void *userdata);

/* 返回退出码；信号退出为 128+signal，本地执行错误为 -1。 */
int oc_process_run(char *const argv[], OCProcessLineFn on_line,
                   OCProcessCancelFn should_cancel, void *userdata);

#endif
