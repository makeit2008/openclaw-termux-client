/* SPDX-License-Identifier: GPL-3.0-or-later */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#include "connection.h"

#define CHECK(condition)                                                                    \
  do {                                                                                      \
    if (!(condition)) {                                                                     \
      fprintf(stderr, "FAILED %s:%d: %s\n", __FILE__, __LINE__, #condition);              \
      return 1;                                                                             \
    }                                                                                       \
  } while (0)

static int write_text(const char *path, const char *text)
{
  FILE *file = fopen(path, "w");
  if (!file) {
    return 0;
  }
  int ok = fputs(text, file) >= 0;
  return fclose(file) == 0 && ok;
}

static int read_text(const char *path, char *out, size_t size)
{
  FILE *file = fopen(path, "r");
  if (!file) {
    return 0;
  }
  size_t used = fread(out, 1, size - 1, file);
  int ok = !ferror(file) && !feof(file) ? 0 : 1;
  fclose(file);
  out[used] = '\0';
  return ok;
}

static int valid(OCConnectionConfig *config)
{
  char error[160];
  return oc_connection_validate(config, error, sizeof(error)) == 0;
}

static int invalid(OCConnectionConfig *config, const char *expected)
{
  char error[160] = {0};
  int result = oc_connection_validate(config, error, sizeof(error));
  return result == -1 && strstr(error, expected) != NULL;
}

int main(void)
{
  OCConnectionConfig config;
  char address[600];

  oc_connection_defaults(&config);
  CHECK(config.mode == OC_CONNECTION_LOCAL);
  CHECK(config.transport == OC_TRANSPORT_DIRECT);
  CHECK(config.auth == OC_AUTH_TOKEN);
  CHECK(config.remote_port == 18789);
  CHECK(config.configured == 0);
  CHECK(valid(&config));
  CHECK(oc_connection_display_address(&config, address, sizeof(address)) == 0);
  CHECK(strcmp(address, "127.0.0.1:18789") == 0);

  config.mode = OC_CONNECTION_REMOTE;
  config.configured = 1;
  snprintf(config.url, sizeof(config.url), "  https://gateway.example.ts.net  ");
  CHECK(valid(&config));
  CHECK(strcmp(config.url, "wss://gateway.example.ts.net") == 0);
  CHECK(oc_connection_display_address(&config, address, sizeof(address)) == 0);
  CHECK(strcmp(address, "gateway.example.ts.net:443") == 0);

  snprintf(config.url, sizeof(config.url), "http://127.0.0.1:18789");
  CHECK(valid(&config));
  CHECK(strcmp(config.url, "ws://127.0.0.1:18789") == 0);
  snprintf(config.url, sizeof(config.url), "https://example.com/openclaw");
  CHECK(valid(&config));
  CHECK(strcmp(config.url, "wss://example.com/openclaw") == 0);

  config.url[0] = '\0';
  CHECK(invalid(&config, "URL"));
  snprintf(config.url, sizeof(config.url), "ftp://gateway.local");
  CHECK(invalid(&config, "http"));
  snprintf(config.url, sizeof(config.url), "https://user:secret@example.com");
  CHECK(invalid(&config, "凭据"));
  snprintf(config.url, sizeof(config.url), "https://example.com/?token=secret");
  CHECK(invalid(&config, "查询"));
  snprintf(config.url, sizeof(config.url), "https://example.com/#secret");
  CHECK(invalid(&config, "片段"));
  snprintf(config.url, sizeof(config.url), "https:///missing-host");
  CHECK(invalid(&config, "主机"));
  snprintf(config.url, sizeof(config.url), "http://example.com");
  CHECK(invalid(&config, "HTTPS"));
  snprintf(config.url, sizeof(config.url), "https://example.com:70000");
  CHECK(invalid(&config, "端口"));
  snprintf(config.url, sizeof(config.url), "https://exa mple.com");
  CHECK(invalid(&config, "URL"));

  oc_connection_defaults(&config);
  config.mode = OC_CONNECTION_REMOTE;
  config.transport = OC_TRANSPORT_SSH;
  config.configured = 1;
  snprintf(config.ssh_target, sizeof(config.ssh_target), " operator@gateway.example.com:2222 ");
  config.remote_port = 18790;
  config.auth = OC_AUTH_PASSWORD;
  CHECK(valid(&config));
  CHECK(strcmp(config.ssh_target, "operator@gateway.example.com:2222") == 0);
  CHECK(oc_connection_display_address(&config, address, sizeof(address)) == 0);
  CHECK(strcmp(address, "operator@gateway.example.com:2222 → 127.0.0.1:18790") == 0);

  config.ssh_target[0] = '\0';
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "-oProxyCommand=bad@host");
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "user@@host");
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "user@host:0");
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "user@host:65536");
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "user name@host");
  CHECK(invalid(&config, "SSH"));
  snprintf(config.ssh_target, sizeof(config.ssh_target), "operator@host");
  config.remote_port = 0;
  CHECK(invalid(&config, "端口"));
  config.remote_port = 65536;
  CHECK(invalid(&config, "端口"));
  config.remote_port = 65535;
  CHECK(valid(&config));

  CHECK(oc_connection_parse_port("1") == 1);
  CHECK(oc_connection_parse_port(" 18789 ") == 18789);
  CHECK(oc_connection_parse_port("65535") == 65535);
  CHECK(oc_connection_parse_port("0") == -1);
  CHECK(oc_connection_parse_port("65536") == -1);
  CHECK(oc_connection_parse_port("12x") == -1);
  CHECK(oc_connection_parse_port("") == -1);
  CHECK(oc_connection_parse_port("4294967297") == -1);
  CHECK(oc_connection_parse_port("999999999999999999999999") == -1);

  const char *tmp = getenv("TMPDIR");
  if (!tmp || !*tmp) {
    tmp = "/tmp";
  }
  char root[512];
  CHECK(snprintf(root, sizeof(root), "%s/oc-connection-XXXXXX", tmp) > 0);
  CHECK(mkdtemp(root) != NULL);
  CHECK(setenv("XDG_CONFIG_HOME", root, 1) == 0);

  oc_connection_defaults(&config);
  config.mode = OC_CONNECTION_REMOTE;
  config.transport = OC_TRANSPORT_SSH;
  config.auth = OC_AUTH_PASSWORD;
  config.configured = 1;
  config.remote_port = 19001;
  snprintf(config.url, sizeof(config.url), "wss://saved.example.com/openclaw");
  snprintf(config.ssh_target, sizeof(config.ssh_target), "operator@gateway.example.com:2222");
  CHECK(oc_connection_save(&config) == 0);

  char dir[512];
  char path[512];
  CHECK(snprintf(dir, sizeof(dir), "%s/openclaw", root) > 0);
  CHECK(snprintf(path, sizeof(path), "%s/connection.json", dir) > 0);
  struct stat st;
  CHECK(stat(path, &st) == 0);
  CHECK((st.st_mode & 0777) == 0600);

  OCConnectionConfig loaded;
  CHECK(oc_connection_load(&loaded) == 1);
  CHECK(loaded.mode == OC_CONNECTION_REMOTE);
  CHECK(loaded.transport == OC_TRANSPORT_SSH);
  CHECK(loaded.auth == OC_AUTH_PASSWORD);
  CHECK(loaded.configured == 1);
  CHECK(loaded.remote_port == 19001);
  CHECK(strcmp(loaded.url, config.url) == 0);
  CHECK(strcmp(loaded.ssh_target, config.ssh_target) == 0);

  char json[4096];
  CHECK(read_text(path, json, sizeof(json)));
  CHECK(strstr(json, "\"token\":") == NULL);
  CHECK(strstr(json, "\"password\":") == NULL);
  CHECK(strstr(json, "operator@gateway.example.com") != NULL);

  CHECK(write_text(path, "{\"mode\":\"remote\",\"configured\":true,\"token\":\"do-not-load\"}"));
  CHECK(oc_connection_load(&loaded) == 0);
  CHECK(loaded.mode == OC_CONNECTION_LOCAL && loaded.configured == 0);

  CHECK(write_text(path, "not json"));
  CHECK(oc_connection_load(&loaded) == 0);
  CHECK(loaded.mode == OC_CONNECTION_LOCAL && loaded.configured == 0);

  oc_connection_defaults(&config);
  config.mode = OC_CONNECTION_REMOTE;
  config.configured = 1;
  CHECK(oc_connection_save(&config) == -1);

  CHECK(unlink(path) == 0);
  CHECK(rmdir(dir) == 0);
  CHECK(rmdir(root) == 0);
  puts("connection: all tests passed");
  return 0;
}
