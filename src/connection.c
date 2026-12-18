/* 连接配置只保存非敏感字段；token/password 由调用方单独保管。
 *
 * SPDX-License-Identifier: GPL-3.0-or-later */
#include "connection.h"

#include <arpa/inet.h>
#include <ctype.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/stat.h>

#define OC_CONFIG_PATH_MAX 512
#define OC_JSON_MAX 4096

static int fail(char *error, size_t size, const char *message)
{
  if (error && size) {
    snprintf(error, size, "%s", message);
  }
  return -1;
}

void oc_connection_defaults(OCConnectionConfig *config)
{
  memset(config, 0, sizeof(*config));
  config->mode = OC_CONNECTION_LOCAL;
  config->transport = OC_TRANSPORT_DIRECT;
  config->auth = OC_AUTH_TOKEN;
  config->remote_port = 18789;
}

static void trim(char *text)
{
  char *start = text;
  while (*start && isspace((unsigned char)*start)) {
    start++;
  }
  if (start != text) {
    memmove(text, start, strlen(start) + 1);
  }
  size_t len = strlen(text);
  while (len && isspace((unsigned char)text[len - 1])) {
    text[--len] = '\0';
  }
}

typedef struct {
  char host[300];
  int port;
  int secure;
} ParsedUrl;

static int parse_port(const char *text, int *port)
{
  if (!*text) {
    return 0;
  }
  char *end = NULL;
  errno = 0;
  long value = strtol(text, &end, 10);
  if (errno || !end || *end || value < 1 || value > 65535) {
    return 0;
  }
  *port = (int)value;
  return 1;
}

static int private_host(const char *raw_host)
{
  char host[300];
  snprintf(host, sizeof(host), "%s", raw_host);
  size_t len = strlen(host);
  if (len >= 2 && host[0] == '[' && host[len - 1] == ']') {
    memmove(host, host + 1, len - 2);
    host[len - 2] = '\0';
  }
  for (char *p = host; *p; p++) {
    *p = (char)tolower((unsigned char)*p);
  }
  if (strcmp(host, "localhost") == 0) {
    return 1;
  }
  len = strlen(host);
  if ((len >= 6 && strcmp(host + len - 6, ".local") == 0) ||
      (len >= 7 && strcmp(host + len - 7, ".ts.net") == 0)) {
    return 1;
  }

  struct in_addr v4;
  if (inet_pton(AF_INET, host, &v4) == 1) {
    const unsigned char *bytes = (const unsigned char *)&v4.s_addr;
    return bytes[0] == 127 || bytes[0] == 10 ||
           (bytes[0] == 172 && bytes[1] >= 16 && bytes[1] <= 31) ||
           (bytes[0] == 192 && bytes[1] == 168) ||
           (bytes[0] == 169 && bytes[1] == 254) ||
           (bytes[0] == 100 && bytes[1] >= 64 && bytes[1] <= 127);
  }
  struct in6_addr v6;
  if (inet_pton(AF_INET6, host, &v6) == 1) {
    const unsigned char *b = v6.s6_addr;
    static const unsigned char loopback[16] = {0, 0, 0, 0, 0, 0, 0, 0,
                                               0, 0, 0, 0, 0, 0, 0, 1};
    return memcmp(b, loopback, 16) == 0 || (b[0] & 0xfe) == 0xfc ||
           (b[0] == 0xfe && (b[1] & 0xc0) == 0x80);
  }
  return 0;
}

static int parse_url(const char *url, ParsedUrl *parsed, char *error, size_t error_size)
{
  if (!*url) {
    return fail(error, error_size, "请输入网关 URL。");
  }
  for (const unsigned char *p = (const unsigned char *)url; *p; p++) {
    if (*p <= 0x20 || *p == 0x7f || *p == '"' || *p == '\\' || *p == '<' || *p == '>') {
      return fail(error, error_size, "请输入有效的网关 URL。");
    }
  }

  const char *scheme_end = strstr(url, "://");
  if (!scheme_end) {
    return fail(error, error_size, "请输入有效的网关 URL，例如 https://gateway.example.com。");
  }
  size_t scheme_len = (size_t)(scheme_end - url);
  int plain = 0;
  if ((scheme_len == 4 && strncasecmp(url, "http", 4) == 0) ||
      (scheme_len == 2 && strncasecmp(url, "ws", 2) == 0)) {
    plain = 1;
    parsed->secure = 0;
  }
  else if ((scheme_len == 5 && strncasecmp(url, "https", 5) == 0) ||
           (scheme_len == 3 && strncasecmp(url, "wss", 3) == 0)) {
    parsed->secure = 1;
  }
  else {
    return fail(error, error_size, "网关 URL 仅支持 http://、https://、ws:// 或 wss://。");
  }

  if (strchr(url, '?') || strchr(url, '#')) {
    return fail(error, error_size, "网关 URL 不能包含查询参数或片段。");
  }
  const char *authority = scheme_end + 3;
  const char *path = strchr(authority, '/');
  size_t authority_len = path ? (size_t)(path - authority) : strlen(authority);
  if (!authority_len) {
    return fail(error, error_size, "网关 URL 必须包含主机名。");
  }
  char host_port[300];
  if (authority_len >= sizeof(host_port)) {
    return fail(error, error_size, "网关 URL 主机名过长。");
  }
  memcpy(host_port, authority, authority_len);
  host_port[authority_len] = '\0';
  if (strchr(host_port, '@')) {
    return fail(error, error_size, "网关 URL 不能包含凭据，请使用独立凭据输入框。");
  }

  char *port_text = NULL;
  if (host_port[0] == '[') {
    char *close = strchr(host_port, ']');
    if (!close || close == host_port + 1 ||
        (close[1] && (close[1] != ':' || !close[2]))) {
      return fail(error, error_size, "网关 URL 必须包含有效的主机名和端口。");
    }
    *close = '\0';
    snprintf(parsed->host, sizeof(parsed->host), "%s", host_port + 1);
    port_text = close[1] ? close + 2 : NULL;
  }
  else {
    char *first = strchr(host_port, ':');
    char *last = strrchr(host_port, ':');
    if (first != last) {
      return fail(error, error_size, "IPv6 网关地址必须使用方括号。");
    }
    if (last) {
      *last = '\0';
      port_text = last + 1;
    }
    if (!*host_port) {
      return fail(error, error_size, "网关 URL 必须包含主机名。");
    }
    snprintf(parsed->host, sizeof(parsed->host), "%s", host_port);
  }

  parsed->port = parsed->secure ? 443 : 80;
  if (port_text && !parse_port(port_text, &parsed->port)) {
    return fail(error, error_size, "网关端口必须在 1 到 65535 之间。");
  }
  if (plain && !private_host(parsed->host)) {
    return fail(error, error_size, "公网网关必须使用 HTTPS 或 WSS；明文仅限本机和私有网络。");
  }
  return 0;
}

static int validate_ssh(char *target, char *error, size_t error_size)
{
  trim(target);
  const char *message = "请输入有效的 SSH 目标，例如 operator@gateway.example.com 或 operator@host:2222。";
  size_t len = strlen(target);
  if (!len || target[0] == '-') {
    return fail(error, error_size, message);
  }
  for (const unsigned char *p = (const unsigned char *)target; *p; p++) {
    if (iscntrl(*p) || isspace(*p)) {
      return fail(error, error_size, message);
    }
  }
  const char *at = strchr(target, '@');
  if (at && (at == target || at[1] == '\0' || at[1] == '-' || strchr(at + 1, '@'))) {
    return fail(error, error_size, message);
  }
  const char *host = at ? at + 1 : target;
  if (!*host || *host == '-' || *host == ':') {
    return fail(error, error_size, message);
  }
  const char *first_colon = strchr(host, ':');
  const char *last_colon = strrchr(host, ':');
  if (last_colon) {
    int ssh_port;
    if (first_colon != last_colon || last_colon == host || !last_colon[1] ||
        !parse_port(last_colon + 1, &ssh_port)) {
      return fail(error, error_size, message);
    }
  }
  return 0;
}

int oc_connection_validate(OCConnectionConfig *config, char *error, size_t error_size)
{
  if (error && error_size) {
    error[0] = '\0';
  }
  if (!config || (config->mode != OC_CONNECTION_LOCAL && config->mode != OC_CONNECTION_REMOTE) ||
      (config->transport != OC_TRANSPORT_DIRECT && config->transport != OC_TRANSPORT_SSH) ||
      (config->auth != OC_AUTH_TOKEN && config->auth != OC_AUTH_PASSWORD)) {
    return fail(error, error_size, "连接配置无效。");
  }
  config->configured = !!config->configured;
  trim(config->url);
  trim(config->ssh_target);
  if (config->mode == OC_CONNECTION_LOCAL) {
    return 0;
  }
  if (config->transport == OC_TRANSPORT_SSH) {
    if (validate_ssh(config->ssh_target, error, error_size) != 0) {
      return -1;
    }
    if (config->remote_port < 1 || config->remote_port > 65535) {
      return fail(error, error_size, "网关端口必须在 1 到 65535 之间。");
    }
    return 0;
  }

  ParsedUrl parsed;
  if (parse_url(config->url, &parsed, error, error_size) != 0) {
    return -1;
  }
  const char *rest = strstr(config->url, "://") + 3;
  char normalized[OC_CONNECTION_URL_MAX];
  int length = snprintf(normalized, sizeof(normalized), "%s://%s",
                        parsed.secure ? "wss" : "ws", rest);
  if (length < 0 || length >= (int)sizeof(normalized)) {
    return fail(error, error_size, "网关 URL 过长。");
  }
  char *slash = strchr(normalized, '/');
  if (slash) {
    slash = strchr(slash + 2, '/');
  }
  if (slash && slash[1] == '\0') {
    *slash = '\0';
  }
  snprintf(config->url, sizeof(config->url), "%s", normalized);
  return 0;
}

int oc_connection_parse_port(const char *text)
{
  if (!text) {
    return -1;
  }
  while (isspace((unsigned char)*text)) {
    text++;
  }
  char *end = NULL;
  errno = 0;
  long value = strtol(text, &end, 10);
  if (end == text || errno) {
    return -1;
  }
  while (isspace((unsigned char)*end)) {
    end++;
  }
  return *end == '\0' && value >= 1 && value <= 65535 ? (int)value : -1;
}

int oc_connection_display_address(const OCConnectionConfig *config, char *out, size_t out_size)
{
  if (!config || !out || !out_size) {
    return -1;
  }
  if (config->mode == OC_CONNECTION_LOCAL) {
    return snprintf(out, out_size, "127.0.0.1:18789") < (int)out_size ? 0 : -1;
  }
  if (config->transport == OC_TRANSPORT_SSH) {
    return snprintf(out, out_size, "%s → 127.0.0.1:%d", config->ssh_target,
                    config->remote_port) < (int)out_size ? 0 : -1;
  }
  OCConnectionConfig copy = *config;
  if (oc_connection_validate(&copy, NULL, 0) != 0) {
    return -1;
  }
  ParsedUrl parsed;
  if (parse_url(copy.url, &parsed, NULL, 0) != 0) {
    return -1;
  }
  const int ipv6 = strchr(parsed.host, ':') != NULL;
  return snprintf(out, out_size, ipv6 ? "[%s]:%d" : "%s:%d", parsed.host, parsed.port) <
                 (int)out_size
             ? 0
             : -1;
}

static int config_dir(char out[OC_CONFIG_PATH_MAX])
{
  const char *xdg = getenv("XDG_CONFIG_HOME");
  if (xdg && *xdg) {
    return snprintf(out, OC_CONFIG_PATH_MAX, "%s/openclaw", xdg) < OC_CONFIG_PATH_MAX;
  }
  const char *home = getenv("HOME");
  return home && *home &&
         snprintf(out, OC_CONFIG_PATH_MAX, "%s/.config/openclaw", home) < OC_CONFIG_PATH_MAX;
}

static int config_path(char out[OC_CONFIG_PATH_MAX])
{
  char dir[OC_CONFIG_PATH_MAX];
  return config_dir(dir) &&
         snprintf(out, OC_CONFIG_PATH_MAX, "%s/connection.json", dir) < OC_CONFIG_PATH_MAX;
}

static void json_ws(const char **p)
{
  while (isspace((unsigned char)**p)) {
    (*p)++;
  }
}

static int hex_digit(char c)
{
  if (c >= '0' && c <= '9') {
    return c - '0';
  }
  if (c >= 'a' && c <= 'f') {
    return c - 'a' + 10;
  }
  if (c >= 'A' && c <= 'F') {
    return c - 'A' + 10;
  }
  return -1;
}

static int json_string(const char **p, char *out, size_t size)
{
  if (**p != '"') {
    return 0;
  }
  (*p)++;
  size_t used = 0;
  while (**p && **p != '"') {
    unsigned int code = (unsigned char)**p;
    if (code < 0x20) {
      return 0;
    }
    if (code == '\\') {
      (*p)++;
      char escape = **p;
      if (!escape) {
        return 0;
      }
      (*p)++;
      switch (escape) {
        case '"': code = '"'; break;
        case '\\': code = '\\'; break;
        case '/': code = '/'; break;
        case 'b': code = '\b'; break;
        case 'f': code = '\f'; break;
        case 'n': code = '\n'; break;
        case 'r': code = '\r'; break;
        case 't': code = '\t'; break;
        case 'u': {
          code = 0;
          for (int i = 0; i < 4; i++) {
            int digit = hex_digit((*p)[i]);
            if (digit < 0) {
              return 0;
            }
            code = code * 16 + (unsigned int)digit;
          }
          *p += 4;
          if (!code || code > 0x7f) {
            return 0;
          }
          break;
        }
        default: return 0;
      }
    }
    else {
      (*p)++;
    }
    if (used + 1 >= size) {
      return 0;
    }
    out[used++] = (char)code;
  }
  if (**p != '"') {
    return 0;
  }
  (*p)++;
  out[used] = '\0';
  return 1;
}

static int json_literal(const char **p, const char *word)
{
  size_t len = strlen(word);
  if (strncmp(*p, word, len) != 0) {
    return 0;
  }
  *p += len;
  return 1;
}

static int json_integer(const char **p, long *value)
{
  char *end = NULL;
  errno = 0;
  *value = strtol(*p, &end, 10);
  if (end == *p || errno) {
    return 0;
  }
  *p = end;
  return 1;
}

static int json_skip_value(const char **p)
{
  char ignored[OC_CONNECTION_URL_MAX];
  long number;
  json_ws(p);
  return json_string(p, ignored, sizeof(ignored)) || json_integer(p, &number) ||
         json_literal(p, "true") || json_literal(p, "false") || json_literal(p, "null");
}

static int copy_field(char *dst, size_t size, const char *src)
{
  if (strlen(src) >= size) {
    return 0;
  }
  memcpy(dst, src, strlen(src) + 1);
  return 1;
}

int oc_connection_load(OCConnectionConfig *config)
{
  oc_connection_defaults(config);
  char path[OC_CONFIG_PATH_MAX];
  if (!config_path(path)) {
    return 0;
  }
  FILE *file = fopen(path, "r");
  if (!file) {
    return 0;
  }
  char json[OC_JSON_MAX];
  size_t size = fread(json, 1, sizeof(json) - 1, file);
  int ok = !ferror(file) && fgetc(file) == EOF;
  fclose(file);
  if (!ok) {
    return 0;
  }
  json[size] = '\0';

  OCConnectionConfig loaded;
  oc_connection_defaults(&loaded);
  const char *p = json;
  unsigned int seen = 0;
  json_ws(&p);
  if (*p++ != '{') {
    return 0;
  }
  json_ws(&p);
  if (*p == '}') {
    p++;
  }
  else {
    for (;;) {
      char key[32];
      char value[OC_CONNECTION_URL_MAX];
      long number;
      json_ws(&p);
      if (!json_string(&p, key, sizeof(key))) {
        return 0;
      }
      json_ws(&p);
      if (*p++ != ':') {
        return 0;
      }
      json_ws(&p);

      unsigned int bit = 0;
      if (strcmp(key, "mode") == 0) {
        bit = 1;
        if (!json_string(&p, value, sizeof(value))) return 0;
        if (strcmp(value, "local") == 0) loaded.mode = OC_CONNECTION_LOCAL;
        else if (strcmp(value, "remote") == 0) loaded.mode = OC_CONNECTION_REMOTE;
        else return 0;
      }
      else if (strcmp(key, "transport") == 0) {
        bit = 2;
        if (!json_string(&p, value, sizeof(value))) return 0;
        if (strcmp(value, "direct") == 0) loaded.transport = OC_TRANSPORT_DIRECT;
        else if (strcmp(value, "ssh") == 0) loaded.transport = OC_TRANSPORT_SSH;
        else return 0;
      }
      else if (strcmp(key, "auth") == 0) {
        bit = 4;
        if (!json_string(&p, value, sizeof(value))) return 0;
        if (strcmp(value, "token") == 0) loaded.auth = OC_AUTH_TOKEN;
        else if (strcmp(value, "password") == 0) loaded.auth = OC_AUTH_PASSWORD;
        else return 0;
      }
      else if (strcmp(key, "url") == 0) {
        bit = 8;
        if (!json_string(&p, value, sizeof(value)) ||
            !copy_field(loaded.url, sizeof(loaded.url), value)) return 0;
      }
      else if (strcmp(key, "sshTarget") == 0) {
        bit = 16;
        if (!json_string(&p, value, sizeof(value)) ||
            !copy_field(loaded.ssh_target, sizeof(loaded.ssh_target), value)) return 0;
      }
      else if (strcmp(key, "remotePort") == 0) {
        bit = 32;
        if (!json_integer(&p, &number) || number < 0 || number > 65536) return 0;
        loaded.remote_port = (int)number;
      }
      else if (strcmp(key, "configured") == 0) {
        bit = 64;
        if (json_literal(&p, "true")) loaded.configured = 1;
        else if (json_literal(&p, "false")) loaded.configured = 0;
        else return 0;
      }
      else if (!json_skip_value(&p)) {
        return 0;
      }
      if (bit) {
        if (seen & bit) return 0;
        seen |= bit;
      }
      json_ws(&p);
      if (*p == '}') {
        p++;
        break;
      }
      if (*p++ != ',') {
        return 0;
      }
    }
  }
  json_ws(&p);
  if (*p || seen != 127 || oc_connection_validate(&loaded, NULL, 0) != 0) {
    return 0;
  }
  *config = loaded;
  return 1;
}

static int json_write_string(FILE *file, const char *text)
{
  if (fputc('"', file) == EOF) {
    return 0;
  }
  for (const unsigned char *p = (const unsigned char *)text; *p; p++) {
    int ok;
    switch (*p) {
      case '"': ok = fputs("\\\"", file) >= 0; break;
      case '\\': ok = fputs("\\\\", file) >= 0; break;
      case '\b': ok = fputs("\\b", file) >= 0; break;
      case '\f': ok = fputs("\\f", file) >= 0; break;
      case '\n': ok = fputs("\\n", file) >= 0; break;
      case '\r': ok = fputs("\\r", file) >= 0; break;
      case '\t': ok = fputs("\\t", file) >= 0; break;
      default:
        ok = *p < 0x20 ? fprintf(file, "\\u%04x", *p) > 0 : fputc(*p, file) != EOF;
    }
    if (!ok) {
      return 0;
    }
  }
  return fputc('"', file) != EOF;
}

static int write_config(FILE *file, const OCConnectionConfig *config)
{
  int ok = fprintf(file, "{\"mode\":\"%s\",\"transport\":\"%s\",\"auth\":\"%s\",\"url\":",
                   config->mode == OC_CONNECTION_LOCAL ? "local" : "remote",
                   config->transport == OC_TRANSPORT_DIRECT ? "direct" : "ssh",
                   config->auth == OC_AUTH_TOKEN ? "token" : "password") > 0 &&
           json_write_string(file, config->url) && fputs(",\"sshTarget\":", file) >= 0 &&
           json_write_string(file, config->ssh_target) &&
           fprintf(file, ",\"remotePort\":%d,\"configured\":%s}\n", config->remote_port,
                   config->configured ? "true" : "false") > 0;
  return ok;
}

int oc_connection_save(const OCConnectionConfig *config)
{
  if (!config) {
    return -1;
  }
  OCConnectionConfig checked = *config;
  if (oc_connection_validate(&checked, NULL, 0) != 0) {
    return -1;
  }
  char dir[OC_CONFIG_PATH_MAX];
  char path[OC_CONFIG_PATH_MAX];
  if (!config_dir(dir) || !config_path(path)) {
    return -1;
  }
  char *slash = strrchr(dir, '/');
  if (!slash) {
    return -1;
  }
  *slash = '\0';
  if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
    return -1;
  }
  *slash = '/';
  if (mkdir(dir, 0700) != 0 && errno != EEXIST) {
    return -1;
  }

  char tmp[OC_CONFIG_PATH_MAX];
  if (snprintf(tmp, sizeof(tmp), "%s.tmp", path) >= (int)sizeof(tmp)) {
    return -1;
  }
  FILE *file = fopen(tmp, "w");
  if (!file) {
    return -1;
  }
  int ok = chmod(tmp, 0600) == 0 && write_config(file, &checked);
  if (fclose(file) != 0) {
    ok = 0;
  }
  if (!ok || rename(tmp, path) != 0) {
    remove(tmp);
    return -1;
  }
  return 0;
}
