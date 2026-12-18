/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>

#include "ssh.h"

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

int main(void)
{
  const char *transient[] = {
      "Connection refused",
      "Connection reset by peer",
      "kex_exchange_identification: read: Connection timed out",
      "ssh_exchange_identification: Connection closed by remote host",
      "Connection timed out during banner exchange",
      "Temporary failure in name resolution",
      "Network is unreachable",
      "No route to host",
  };
  for (unsigned long i = 0; i < sizeof(transient) / sizeof(transient[0]); i++) {
    CHECK(oc_ssh_retryable(transient[i]));
  }

  const char *permanent[] = {
      "Permission denied (publickey).",
      "Permission denied (password).",
      "Authentication failed",
      "Host key verification failed.",
      "Bad configuration option: foo",
      "Could not resolve hostname: permanent failure",
      "",
  };
  for (unsigned long i = 0; i < sizeof(permanent) / sizeof(permanent[0]); i++) {
    CHECK(!oc_ssh_retryable(permanent[i]));
  }
  CHECK(!oc_ssh_retryable(NULL));

  puts("ssh: all tests passed");
  return 0;
}
