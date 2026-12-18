/* SPDX-License-Identifier: GPL-3.0-or-later */
#include "ssh.h"

#include <ctype.h>
#include <stddef.h>
#include <string.h>

static int contains_case(const char *text, const char *needle)
{
  size_t length = strlen(needle);
  for (const char *start = text; *start; start++) {
    size_t i = 0;
    while (i < length && start[i] &&
           tolower((unsigned char)start[i]) == tolower((unsigned char)needle[i])) {
      i++;
    }
    if (i == length) {
      return 1;
    }
  }
  return 0;
}

int oc_ssh_retryable(const char *message)
{
  if (!message) {
    return 0;
  }
  static const char *const transient[] = {
      "connection refused",
      "connection reset by peer",
      "kex_exchange_identification: read:",
      "ssh_exchange_identification: connection closed",
      "connection timed out during banner exchange",
      "temporary failure in name resolution",
      "network is unreachable",
      "no route to host",
  };
  for (size_t i = 0; i < sizeof(transient) / sizeof(transient[0]); i++) {
    if (contains_case(message, transient[i])) {
      return 1;
    }
  }
  return 0;
}
