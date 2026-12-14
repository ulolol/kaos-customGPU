#!/usr/bin/env python3
"""
Shared kaos-customgpu runtime performance, compatibility & SELinux-safe
per-app tuning layer across iq12 (A750), f7 (A825), and x60 (A650):

  1. src/util/kaos_tuning.{c,h}
     - Resolves Android package name from /proc/self/cmdline (stripping :proc).
     - Reads SELinux-safe config in priority order:
         env vars (TU_KGSL_PWR_HINT, KAOS_*, MESA_SHADER_CACHE_DISABLE)
         -> <carrier_lib_dir>/kaosgfx_tuning.conf via dladdr() (Root Mode)
         -> /sdcard/Android/data/<pkg>/files/kaosgfx/kaosgfx_tuning.conf &
            kaosgfx_driver_config.json (Shizuku/Patch Mode)
         -> Built-in per-package benchmark/app profiles
         -> Android defaults (auto on-disk shader cache for app UIDs >= 10000).
  2. src/util/os_misc.c
     - Skips SELinux-denied "vendor." Android sysprop lookups for untrusted app
       UIDs (>= 10000), eliminating per-shader-compile Bionic property denials.
  3. src/util/disk_cache_os.c, disk_cache.c, mesa_cache_db_multipart.c
     - Enables compact LRU-evicted DISK_CACHE_DATABASE (8 parts) by default on
       Android inside /data/user/<user_id>/<pkg>/cache unless explicitly disabled.
  4. src/freedreno/vulkan/tu_queue.h & tu_knl_kgsl.cc
     - Wires lazy KGSL_CONTEXT_PWR_CONSTRAINT + KGSL_CONSTRAINT_PWR_MAX (applied
       on first non-empty GPU submit so compile/probe contexts don't pre-heat).
     - Chunks IOCTL_KGSL_GPU_COMMAND submits > 1024 IBs (under kernel
       KGSL_MAX_NUMIBS = 2000 limit).
  5. src/freedreno/vulkan/tu_device.cc
     - Applies kaos_tuning_get() drirc overrides (concurrent binning,
       independent icache miss, cached-coherent memory type replacement,
       subgroup size 64 restriction, device-local-only memory type,
       disable conservative LRZ, disable conservative FDM binning, autotune)
       before TU_DEBUG overrides.
"""
import argparse
import os
import sys


KAOS_TUNING_H = """\
/*
 * Copyright 2026 Kaos (kaos-customgpu)
 * SPDX-License-Identifier: MIT
 */

#ifndef UTIL_KAOS_TUNING_H
#define UTIL_KAOS_TUNING_H

#include <stdbool.h>
#include <stddef.h>

#ifdef __cplusplus
extern "C" {
#endif

struct kaos_tuning {
   char target[16];
   char pkg[128];
   char source[32];
   bool pwr_hint;
   int force_cb;          /* -1 = drirc default, 0 = off, 1 = on */
   int icache_miss;       /* -1 = drirc default, 0 = off, 1 = on */
   int cached_coherent;   /* -1 = drirc default, 0 = off, 1 = on */
   int restrict_sg64;     /* -1 = drirc default, 0 = off, 1 = on */
   int device_local_only; /* -1 = drirc default, 0 = off, 1 = on */
   int no_cons_lrz;       /* -1 = drirc default, 0 = off, 1 = on */
   int no_cons_fdm;       /* -1 = drirc default, 0 = off, 1 = on */
   int disk_cache;        /*  0 = off, 1 = on */
   char autotune[32];     /* "" = drirc default */
};

const struct kaos_tuning *kaos_tuning_get(void);
const char *kaos_get_package_name(void);
bool kaos_get_android_cache_dir(char *out, size_t out_len);

#ifdef __cplusplus
}
#endif

#endif /* UTIL_KAOS_TUNING_H */
"""


def build_kaos_tuning_c(target: str) -> str:
    return f"""\
/*
 * Copyright 2026 Kaos (kaos-customgpu)
 * SPDX-License-Identifier: MIT
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "util/kaos_tuning.h"
#include "util/log.h"

#include <ctype.h>
#include <dlfcn.h>
#include <fcntl.h>
#include <limits.h>
#include <pthread.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define KAOS_TARGET "{target}"

static pthread_once_t g_kaos_once = PTHREAD_ONCE_INIT;
static struct kaos_tuning g_kaos_tuning;

static bool
is_valid_pkg_char(unsigned char c)
{{
   return isalnum(c) || c == '.' || c == '_' || c == '-';
}}

static void
kaos_resolve_pkg(char *out, size_t out_len)
{{
   out[0] = '\\0';
   int fd = open("/proc/self/cmdline", O_RDONLY);
   if (fd < 0)
      return;

   char raw[256];
   ssize_t n = read(fd, raw, sizeof(raw) - 1);
   close(fd);
   if (n <= 0)
      return;
   raw[n] = '\\0';

   /* Strip process suffix (e.g. com.foo:isolated -> com.foo) and any path. */
   char *p = raw;
   char *slash = strrchr(p, '/');
   if (slash && slash[1])
      p = slash + 1;
   char *colon = strchr(p, ':');
   if (colon)
      *colon = '\\0';

   if (!strchr(p, '.') || strstr(p, ".."))
      return;

   size_t len = strlen(p);
   if (len == 0 || len >= out_len)
      return;

   for (size_t i = 0; i < len; i++) {{
      if (!is_valid_pkg_char((unsigned char)p[i]))
         return;
   }}

   memcpy(out, p, len + 1);
}}

static bool
parse_bool_token(const char *v, bool *out)
{{
   if (!v)
      return false;
   if (strcmp(v, "1") == 0 || strcasecmp(v, "true") == 0 || strcasecmp(v, "on") == 0 || strcasecmp(v, "yes") == 0) {{
      *out = true;
      return true;
   }}
   if (strcmp(v, "0") == 0 || strcasecmp(v, "false") == 0 || strcasecmp(v, "off") == 0 || strcasecmp(v, "no") == 0) {{
      *out = false;
      return true;
   }}
   return false;
}}

static void
apply_kv_pair(struct kaos_tuning *kt, const char *key, const char *val)
{{
   bool b = false;
   if (strcmp(key, "pwr_hint") == 0 && parse_bool_token(val, &b)) {{
      kt->pwr_hint = b;
   }} else if (strcmp(key, "force_cb") == 0 && parse_bool_token(val, &b)) {{
      kt->force_cb = b ? 1 : 0;
   }} else if (strcmp(key, "icache_miss") == 0 && parse_bool_token(val, &b)) {{
      kt->icache_miss = b ? 1 : 0;
   }} else if (strcmp(key, "cached_coherent") == 0 && parse_bool_token(val, &b)) {{
      kt->cached_coherent = b ? 1 : 0;
   }} else if (strcmp(key, "restrict_sg64") == 0 && parse_bool_token(val, &b)) {{
      kt->restrict_sg64 = b ? 1 : 0;
   }} else if (strcmp(key, "device_local_only") == 0 && parse_bool_token(val, &b)) {{
      kt->device_local_only = b ? 1 : 0;
   }} else if (strcmp(key, "no_cons_lrz") == 0 && parse_bool_token(val, &b)) {{
      kt->no_cons_lrz = b ? 1 : 0;
   }} else if (strcmp(key, "no_cons_fdm") == 0 && parse_bool_token(val, &b)) {{
      kt->no_cons_fdm = b ? 1 : 0;
   }} else if (strcmp(key, "disk_cache") == 0 && parse_bool_token(val, &b)) {{
      kt->disk_cache = b ? 1 : 0;
   }} else if (strcmp(key, "autotune") == 0 && val[0]) {{
      if (strcmp(val, "default") == 0 || strcmp(val, "none") == 0) {{
         kt->autotune[0] = '\\0';
      }} else {{
         snprintf(kt->autotune, sizeof(kt->autotune), "%s", val);
      }}
   }}
}}

static void
apply_conf_line_tokens(struct kaos_tuning *kt, char *line)
{{
   char *save = NULL;
   char *tok = strtok_r(line, " \\t\\r\\n", &save); /* skip pkg column */
   while ((tok = strtok_r(NULL, " \\t\\r\\n", &save)) != NULL) {{
      char *eq = strchr(tok, '=');
      if (!eq)
         continue;
      *eq = '\\0';
      apply_kv_pair(kt, tok, eq + 1);
   }}
}}

static bool
parse_tuning_conf(const char *path, const char *pkg, struct kaos_tuning *kt, const char *src_tag)
{{
   FILE *f = fopen(path, "r");
   if (!f)
      return false;

   /* Pass 1: apply wildcard '*', Pass 2: apply exact '<pkg>' overrides */
   bool matched = false;
   char buf[512];
   for (int pass = 0; pass < 2; pass++) {{
      if (pass == 1)
         rewind(f);
      while (fgets(buf, sizeof(buf), f)) {{
         char *p = buf;
         while (*p == ' ' || *p == '\\t')
            p++;
         if (*p == '\\0' || *p == '#' || *p == '\\r' || *p == '\\n')
            continue;

         size_t plen = strcspn(p, " \\t\\r\\n");
         if (plen == 0)
            continue;

         bool is_star = (plen == 1 && p[0] == '*');
         bool is_pkg = (pkg[0] && strlen(pkg) == plen && strncmp(p, pkg, plen) == 0);
         if ((pass == 0 && is_star) || (pass == 1 && is_pkg)) {{
            apply_conf_line_tokens(kt, p);
            matched = true;
         }}
      }}
   }}
   fclose(f);
   if (matched)
      snprintf(kt->source, sizeof(kt->source), "%s", src_tag);
   return matched;
}}

static bool
json_scan_bool(const char *buf, const char *key, bool *out)
{{
   const char *hit = strstr(buf, key);
   if (!hit)
      return false;
   const char *p = strchr(hit + strlen(key), ':');
   if (!p)
      return false;
   p++;
   while (*p == ' ' || *p == '\\t' || *p == '\\r' || *p == '\\n')
      p++;
   if (strncmp(p, "true", 4) == 0) {{
      *out = true;
      return true;
   }}
   if (strncmp(p, "false", 5) == 0) {{
      *out = false;
      return true;
   }}
   return false;
}}

static bool
json_scan_string(const char *buf, const char *key, char *out, size_t out_len)
{{
   const char *hit = strstr(buf, key);
   if (!hit)
      return false;
   const char *p = strchr(hit + strlen(key), ':');
   if (!p)
      return false;
   p++;
   while (*p == ' ' || *p == '\\t' || *p == '\\r' || *p == '\\n')
      p++;
   if (*p != '"')
      return false;
   p++;
   const char *end = strchr(p, '"');
   if (!end)
      return false;
   size_t len = (size_t)(end - p);
   if (len == 0 || len >= out_len)
      return false;
   memcpy(out, p, len);
   out[len] = '\\0';
   return true;
}}

static bool
parse_sdcard_json(const char *path, struct kaos_tuning *kt)
{{
   FILE *f = fopen(path, "r");
   if (!f)
      return false;
   char buf[4096];
   size_t n = fread(buf, 1, sizeof(buf) - 1, f);
   fclose(f);
   if (n == 0)
      return false;
   buf[n] = '\\0';

   bool b = false;
   bool any = false;
   char strv[32];
   if (json_scan_bool(buf, "\\"pwrHint\\"", &b)) {{ kt->pwr_hint = b; any = true; }}
   if (json_scan_bool(buf, "\\"concurrentBinning\\"", &b)) {{ kt->force_cb = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"shaderDiskCache\\"", &b)) {{ kt->disk_cache = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"cachedCoherent\\"", &b)) {{ kt->cached_coherent = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"restrictSubgroup64\\"", &b)) {{ kt->restrict_sg64 = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"deviceLocalOnly\\"", &b)) {{ kt->device_local_only = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"disableConservativeLrz\\"", &b)) {{ kt->no_cons_lrz = b ? 1 : 0; any = true; }}
   if (json_scan_bool(buf, "\\"disableConservativeFdm\\"", &b)) {{ kt->no_cons_fdm = b ? 1 : 0; any = true; }}
   if (json_scan_string(buf, "\\"autotuneAlgo\\"", strv, sizeof(strv))) {{
      apply_kv_pair(kt, "autotune", strv);
      any = true;
   }}
   if (any)
      snprintf(kt->source, sizeof(kt->source), "sdcard-json");
   return any;
}}

static void
apply_builtin_profiles(struct kaos_tuning *kt)
{{
   if (strcmp(kt->pkg, "com.futuremark.dmandroid.application") == 0) {{
      kt->force_cb = 1;
      kt->icache_miss = 1;
      kt->disk_cache = 1;
      snprintf(kt->source, sizeof(kt->source), "builtin-3dmark");
   }} else if (strcmp(kt->pkg, "com.primatelabs.parkdale") == 0) {{
      kt->pwr_hint = true;
      kt->disk_cache = 1;
      snprintf(kt->source, sizeof(kt->source), "builtin-gb7");
   }}
}}

static void
apply_env_overrides(struct kaos_tuning *kt)
{{
   bool b = false;
   bool touched = false;
   const char *v;

   v = getenv("TU_KGSL_PWR_HINT");
   if (v && parse_bool_token(v, &b)) {{ kt->pwr_hint = b; touched = true; }}
   v = getenv("MESA_SHADER_CACHE_DISABLE");
   if (v && parse_bool_token(v, &b)) {{ kt->disk_cache = b ? 0 : 1; touched = true; }}
   v = getenv("KAOS_DISK_CACHE");
   if (v && parse_bool_token(v, &b)) {{ kt->disk_cache = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_FORCE_CB");
   if (v && parse_bool_token(v, &b)) {{ kt->force_cb = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_ICACHE_MISS");
   if (v && parse_bool_token(v, &b)) {{ kt->icache_miss = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_CACHED_COHERENT");
   if (v && parse_bool_token(v, &b)) {{ kt->cached_coherent = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_RESTRICT_SG64");
   if (v && parse_bool_token(v, &b)) {{ kt->restrict_sg64 = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_DEVICE_LOCAL_ONLY");
   if (v && parse_bool_token(v, &b)) {{ kt->device_local_only = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_NO_CONS_LRZ");
   if (v && parse_bool_token(v, &b)) {{ kt->no_cons_lrz = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_NO_CONS_FDM");
   if (v && parse_bool_token(v, &b)) {{ kt->no_cons_fdm = b ? 1 : 0; touched = true; }}
   v = getenv("KAOS_AUTOTUNE");
   if (v && v[0]) {{
      snprintf(kt->autotune, sizeof(kt->autotune), "%s", v);
      touched = true;
   }}
   if (touched)
      snprintf(kt->source, sizeof(kt->source), "env");
}}

static void
kaos_tuning_init(void)
{{
   struct kaos_tuning *kt = &g_kaos_tuning;
   memset(kt, 0, sizeof(*kt));
   snprintf(kt->target, sizeof(kt->target), "%s", KAOS_TARGET);
   kt->force_cb = -1;
   kt->icache_miss = -1;
   kt->cached_coherent = -1;
   kt->restrict_sg64 = -1;
   kt->device_local_only = -1;
   kt->no_cons_lrz = -1;
   kt->no_cons_fdm = -1;
   kt->disk_cache = (getuid() >= 10000) ? 1 : 0;
   snprintf(kt->source, sizeof(kt->source), "default");

   kaos_resolve_pkg(kt->pkg, sizeof(kt->pkg));
   if (!kt->pkg[0])
      snprintf(kt->pkg, sizeof(kt->pkg), "unknown");

   /* 1. Built-in per-package benchmark/app profiles (lowest override) */
   apply_builtin_profiles(kt);

   /* 2. Carrier / sibling kaosgfx_tuning.conf next to vulkan.adreno.so */
   Dl_info dli;
   if (dladdr((void *)&kaos_tuning_get, &dli) && dli.dli_fname) {{
      const char *slash = strrchr(dli.dli_fname, '/');
      if (slash) {{
         size_t dir_len = (size_t)(slash - dli.dli_fname);
         char conf_path[PATH_MAX];
         if (dir_len + sizeof("/kaosgfx_tuning.conf") < sizeof(conf_path)) {{
            memcpy(conf_path, dli.dli_fname, dir_len);
            memcpy(conf_path + dir_len, "/kaosgfx_tuning.conf", sizeof("/kaosgfx_tuning.conf"));
            parse_tuning_conf(conf_path, kt->pkg, kt, "carrier");
         }}
      }}
   }}

   /* 3. Shizuku / patch mode per-app sdcard config fallback */
   if (kt->pkg[0] && strcmp(kt->pkg, "unknown") != 0 && getuid() >= 10000) {{
      char sd_path[PATH_MAX];
      snprintf(sd_path, sizeof(sd_path), "/sdcard/Android/data/%s/files/kaosgfx/kaosgfx_driver_config.json", kt->pkg);
      parse_sdcard_json(sd_path, kt);
      snprintf(sd_path, sizeof(sd_path), "/sdcard/Android/data/%s/files/kaosgfx/kaosgfx_tuning.conf", kt->pkg);
      parse_tuning_conf(sd_path, kt->pkg, kt, "sdcard-conf");
   }}

   /* 4. Explicit environment variables always win */
   apply_env_overrides(kt);

   mesa_logi("kaos-customgpu-%s: pkg=%s cfg=%s pwr_hint=%d cb=%d icache=%d cache=%d cached_coh=%d sg64=%d devlocal=%d no_lrz=%d no_fdm=%d autotune=%s",
             kt->target, kt->pkg, kt->source,
             kt->pwr_hint ? 1 : 0, kt->force_cb, kt->icache_miss,
             kt->disk_cache, kt->cached_coherent, kt->restrict_sg64,
             kt->device_local_only, kt->no_cons_lrz, kt->no_cons_fdm,
             kt->autotune[0] ? kt->autotune : "default");
}}

const struct kaos_tuning *
kaos_tuning_get(void)
{{
   pthread_once(&g_kaos_once, kaos_tuning_init);
   return &g_kaos_tuning;
}}

const char *
kaos_get_package_name(void)
{{
   return kaos_tuning_get()->pkg;
}}

bool
kaos_get_android_cache_dir(char *out, size_t out_len)
{{
   uid_t uid = getuid();
   if (uid < 10000)
      return false;

   const struct kaos_tuning *kt = kaos_tuning_get();
   if (!kt->pkg[0] || strcmp(kt->pkg, "unknown") == 0)
      return false;
   if (!strchr(kt->pkg, '.') || strchr(kt->pkg, '/') || strstr(kt->pkg, ".."))
      return false;

   uid_t user_id = uid / 100000;
   snprintf(out, out_len, "/data/user/%u/%s/cache", (unsigned)user_id, kt->pkg);
   if (access(out, W_OK | X_OK) == 0)
      return true;

   if (user_id == 0) {{
      snprintf(out, out_len, "/data/data/%s/cache", kt->pkg);
      if (access(out, W_OK | X_OK) == 0)
         return true;
   }}
   return false;
}}
"""


def write_if_changed(path: str, content: str) -> None:
    if os.path.exists(path):
        with open(path, "r") as f:
            if f.read() == content:
                print(f"  {path}: already up to date")
                return
    with open(path, "w") as f:
        f.write(content)
    print(f"  {path}: written")


def edit_exact(path: str, old: str, new: str, what: str, required: bool = True) -> None:
    with open(path, "r") as f:
        content = f.read()
    if new in content:
        print(f"  {path}: {what} already applied")
        return
    if old not in content:
        if required:
            sys.exit(f"FATAL: {path}: anchor absent for {what}")
        print(f"  WARNING: {path}: anchor absent for {what}, skipping", file=sys.stderr)
        return
    with open(path, "w") as f:
        f.write(content.replace(old, new, 1))
    print(f"  {path}: {what} applied")


def main() -> None:
    parser = argparse.ArgumentParser(description="Apply shared kaos-customgpu perf & runtime tuning stack")
    parser.add_argument("--target", required=True, choices=["iq12", "f7", "x60"])
    args = parser.parse_args()
    target = args.target

    # 1. Create src/util/kaos_tuning.{h,c} and wire into src/util/meson.build
    write_if_changed("src/util/kaos_tuning.h", KAOS_TUNING_H)
    write_if_changed("src/util/kaos_tuning.c", build_kaos_tuning_c(target))

    edit_exact(
        "src/util/meson.build",
        "  'u_idalloc.c',\n  'u_idalloc.h',\n",
        "  'u_idalloc.c',\n  'u_idalloc.h',\n  'kaos_tuning.c',\n  'kaos_tuning.h',\n",
        "register kaos_tuning.{c,h} in files_mesa_util",
    )

    # 2. Auto-enable Android on-disk shader cache in src/util/disk_cache_os.c
    disk_cache_os = "src/util/disk_cache_os.c"
    edit_exact(
        disk_cache_os,
        '#include "util/disk_cache.h"\n#include "util/disk_cache_os.h"',
        '#include "util/disk_cache.h"\n#include "util/disk_cache_os.h"\n#include "util/kaos_tuning.h"',
        "include util/kaos_tuning.h in disk_cache_os.c",
    )
    edit_exact(
        disk_cache_os,
        "   if (path == NULL) {\n"
        "      const char *xdg_cache_home = os_get_option_secure(\"XDG_CACHE_HOME\");\n\n"
        "      if (xdg_cache_home) {\n"
        "         path = concatenate_and_mkdir(mem_ctx, xdg_cache_home, cache_dir_name,\n"
        "                                      mkdir);\n"
        "         if (!path)\n"
        "            return NULL;\n"
        "      }\n"
        "   }\n\n"
        "   if (!path) {\n"
        "      const char *home = os_get_option(\"HOME\");",
        "   if (path == NULL) {\n"
        "      const char *xdg_cache_home = os_get_option_secure(\"XDG_CACHE_HOME\");\n\n"
        "      if (xdg_cache_home) {\n"
        "         path = concatenate_and_mkdir(mem_ctx, xdg_cache_home, cache_dir_name,\n"
        "                                      mkdir);\n"
        "         if (!path)\n"
        "            return NULL;\n"
        "      }\n"
        "   }\n\n"
        "#if DETECT_OS_ANDROID\n"
        "   if (!path) {\n"
        "      char android_cache[512];\n"
        "      if (kaos_get_android_cache_dir(android_cache, sizeof(android_cache))) {\n"
        "         path = concatenate_and_mkdir(mem_ctx, android_cache, cache_dir_name, mkdir);\n"
        "      }\n"
        "   }\n"
        "#endif\n\n"
        "   if (!path) {\n"
        "      const char *home = os_get_option(\"HOME\");",
        "auto-resolve Android /data/user/<uid>/<pkg>/cache dir",
    )
    edit_exact(
        disk_cache_os,
        "#if defined(SHADER_CACHE_DISABLE_BY_DEFAULT) || DETECT_OS_ANDROID\n"
        "   bool disable_by_default = true;\n"
        "#else\n"
        "   bool disable_by_default = false;\n"
        "#endif",
        "#if DETECT_OS_ANDROID\n"
        "   bool disable_by_default = (kaos_tuning_get()->disk_cache == 0);\n"
        "#elif defined(SHADER_CACHE_DISABLE_BY_DEFAULT)\n"
        "   bool disable_by_default = true;\n"
        "#else\n"
        "   bool disable_by_default = false;\n"
        "#endif",
        "enable Android on-disk shader cache by default for app UIDs via kaos_tuning",
    )

    # 2b. Skip SELinux-denied "vendor." Android sysprop lookups for untrusted apps
    #     (getuid() >= 10000), eliminating per-shader-compile Bionic property denials.
    edit_exact(
        "src/util/os_misc.c",
        "   for (int i = 0; i < ARRAY_SIZE(prefices); i++) {\n"
        "      strlcpy(full_key, prefices[i], PROP_NAME_MAX);\n"
        "      strlcat(full_key, key, PROP_NAME_MAX);\n"
        "      len = __system_property_get(full_key, os_android_option_value);\n"
        "      if (len > 0)\n"
        "         return os_android_option_value;\n"
        "   }",
        "   const bool is_untrusted_app = (getuid() >= 10000);\n"
        "   for (int i = 0; i < ARRAY_SIZE(prefices); i++) {\n"
        "      if (is_untrusted_app && strcmp(prefices[i], \"vendor.\") == 0)\n"
        "         continue;\n"
        "      strlcpy(full_key, prefices[i], PROP_NAME_MAX);\n"
        "      strlcat(full_key, key, PROP_NAME_MAX);\n"
        "      len = __system_property_get(full_key, os_android_option_value);\n"
        "      if (len > 0)\n"
        "         return os_android_option_value;\n"
        "   }",
        "skip SELinux-denied vendor.* sysprop lookups for untrusted Android apps",
    )

    # 2c. Default Android on-disk shader cache to compact LRU-evicted
    #     DISK_CACHE_DATABASE (8 parts) instead of 256-bucket multi-file cache.
    edit_exact(
        "src/util/disk_cache.c",
        "   if (debug_get_bool_option(\"MESA_DISK_CACHE_SINGLE_FILE\", false)) {\n"
        "      cache_type = DISK_CACHE_SINGLE_FILE;\n"
        "   } else if (debug_get_bool_option(\"MESA_DISK_CACHE_DATABASE\", false)) {\n"
        "      cache_type = DISK_CACHE_DATABASE;",
        "   if (debug_get_bool_option(\"MESA_DISK_CACHE_SINGLE_FILE\", false)) {\n"
        "      cache_type = DISK_CACHE_SINGLE_FILE;\n"
        "   } else if (debug_get_bool_option(\"MESA_DISK_CACHE_DATABASE\", DETECT_OS_ANDROID ? true : false)) {\n"
        "      cache_type = DISK_CACHE_DATABASE;",
        "default Android disk cache to compact LRU-evicted DISK_CACHE_DATABASE",
    )
    edit_exact(
        "src/util/mesa_cache_db_multipart.c",
        "   db->num_parts = debug_get_num_option(\"MESA_DISK_CACHE_DATABASE_NUM_PARTS\", 50);",
        "   db->num_parts = debug_get_num_option(\"MESA_DISK_CACHE_DATABASE_NUM_PARTS\", DETECT_OS_ANDROID ? 8 : 50);",
        "use 8 compact DB parts on Android instead of 50",
    )

    # 3. Wire lazy KGSL_CONTEXT_PWR_CONSTRAINT + KGSL_CONSTRAINT_PWR_MAX into
    #    tu_queue.h & tu_knl_kgsl.cc (context flag set at create time as required
    #    by msm_kgsl.ko, SETPROPERTY applied lazily on first real GPU submit so
    #    enumeration/shader-compile contexts never pre-heat the SoC).
    edit_exact(
        "src/freedreno/vulkan/tu_queue.h",
        "   uint32_t kgsl_context_index;\n",
        "   uint32_t kgsl_context_index;\n   uint32_t kgsl_pwr_applied_ctx;\n",
        "track per-queue applied KGSL power constraint context ID",
    )

    kgsl_cc = "src/freedreno/vulkan/tu_knl_kgsl.cc"
    edit_exact(
        kgsl_cc,
        '#include "util/u_debug.h"\n',
        '#include "util/kaos_tuning.h"\n#include "util/u_debug.h"\n',
        "include util/kaos_tuning.h in tu_knl_kgsl.cc",
    )
    edit_exact(
        kgsl_cc,
        "static int\n"
        "kgsl_context_create(struct tu_device *dev, uint32_t *context_id)\n"
        "{\n"
        "   struct kgsl_drawctxt_create req = {\n"
        "      .flags = KGSL_CONTEXT_SAVE_GMEM |\n"
        "              KGSL_CONTEXT_NO_GMEM_ALLOC |\n"
        "              KGSL_CONTEXT_PREAMBLE,\n"
        "   };\n\n"
        "   int ret = safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &req);\n"
        "   if (ret)\n"
        "      return ret;\n\n"
        "   *context_id = req.drawctxt_id;\n\n"
        "   return 0;\n"
        "}",
        "static void\n"
        "kgsl_apply_pwr_constraint(struct tu_device *dev, uint32_t context_id)\n"
        "{\n"
        "   struct kgsl_device_constraint_pwrlevel pwrlevel = {\n"
        "      .level = KGSL_CONSTRAINT_PWR_MAX,\n"
        "   };\n"
        "   struct kgsl_device_constraint constraint = {\n"
        "      .type = KGSL_CONSTRAINT_PWRLEVEL,\n"
        "      .context_id = context_id,\n"
        "      .data = &pwrlevel,\n"
        "      .size = sizeof(pwrlevel),\n"
        "   };\n"
        "   struct kgsl_device_getproperty prop = {\n"
        "      .type = KGSL_PROP_PWR_CONSTRAINT,\n"
        "      .value = &constraint,\n"
        "      .sizebytes = sizeof(constraint),\n"
        "   };\n"
        f"   if (safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_SETPROPERTY, &prop) == 0)\n"
        f"      mesa_logi(\"kaos-customgpu-{target}: TU_KGSL_PWR_HINT enabled for ctx %u\", context_id);\n"
        f"   else\n"
        f"      mesa_loge(\"kaos-customgpu-{target}: TU_KGSL_PWR_HINT SETPROPERTY failed ctx=%u errno=%d\", context_id, errno);\n"
        "}\n\n"
        "static int\n"
        "kgsl_context_create(struct tu_device *dev, uint32_t *context_id)\n"
        "{\n"
        "   const bool pwr_hint = kaos_tuning_get()->pwr_hint;\n"
        "   struct kgsl_drawctxt_create req = {\n"
        "      .flags = KGSL_CONTEXT_SAVE_GMEM |\n"
        "              KGSL_CONTEXT_NO_GMEM_ALLOC |\n"
        "              KGSL_CONTEXT_PREAMBLE |\n"
        "              (pwr_hint ? KGSL_CONTEXT_PWR_CONSTRAINT : 0),\n"
        "   };\n\n"
        "   int ret = safe_ioctl(dev->physical_device->local_fd, IOCTL_KGSL_DRAWCTXT_CREATE, &req);\n"
        "   if (ret)\n"
        "      return ret;\n\n"
        "   *context_id = req.drawctxt_id;\n\n"
        "   return 0;\n"
        "}",
        f"kaos-customgpu-{target} lazy runtime-configurable KGSL PWR_HINT",
    )

    # 3b. Chunk large KGSL command-buffer lists (> 1024 IBs) to stay under
    #     kernel kgsl_ioctl_gpu_command KGSL_MAX_NUMIBS (2000 / 0x7d0) limit,
    #     and lazily commit KGSL_PROP_PWR_CONSTRAINT on first non-empty submit.
    edit_exact(
        kgsl_cc,
        "   if (submit->bind_cmds.size == 0) {\n"
        "      struct kgsl_gpu_command req = {\n"
        "         .flags = KGSL_CMDBATCH_SUBMIT_IB_LIST,\n"
        "         .cmdlist = reinterpret_cast<uintptr_t>(submit->commands.data),\n"
        "         .cmdsize = sizeof(struct kgsl_command_object),\n"
        "         .numcmds = util_dynarray_num_elements(&submit->commands,\n"
        "                                               struct kgsl_command_object),\n"
        "         .synclist = reinterpret_cast<uintptr_t>(&sync),\n"
        "         .syncsize = sizeof(sync),\n"
        "         .numsyncs = has_sync != 0 ? 1 : 0,\n"
        "         .context_id = queue->msm_queue_id,\n"
        "      };\n\n"
        "      if (profiling_buffer) {\n"
        "         req.flags |= KGSL_CMDBATCH_PROFILING;\n"
        "         req.objlist = reinterpret_cast<uintptr_t>(&profile_obj);\n"
        "         req.objsize = sizeof(profile_obj);\n"
        "         req.numobjs = 1;\n"
        "      }\n\n"
        "      ret = safe_ioctl(queue->device->physical_device->local_fd,\n"
        "                       IOCTL_KGSL_GPU_COMMAND, &req);\n\n"
        "      int error = ret ? errno : 0;\n"
        "      /* KGSL rejects invalid or detached contexts before queueing command\n"
        "       * work. Retry that request once, using a fresh context and preserving\n"
        "       * its wait. A timestamp from an invalid context cannot be replayed.\n"
        "       */\n"
        "      if (ret && can_replace &&\n"
        "          kgsl_record_context_fault(queue, req.context_id, error) &&\n"
        "          !(wait_sync.state == KGSL_SYNCOBJ_STATE_TS &&\n"
        "            kgsl_context_abandoned(wait_sync.queue, wait_sync.context_id)) &&\n"
        "          kgsl_replace_context(queue)) {\n"
        "         req.context_id = queue->msm_queue_id;\n"
        "         req.timestamp = 0;\n"
        "         ret = safe_ioctl(queue->device->physical_device->local_fd,\n"
        "                          IOCTL_KGSL_GPU_COMMAND, &req);\n"
        "         error = ret ? errno : 0;\n"
        "      }\n\n"
        "      /* EPROTO is a notification after queueing. Never retry that submit. */\n"
        "      profiling_submitted = profiling_buffer && (ret == 0 || error == EPROTO);\n"
        "      if (ret && error == EPROTO && kgsl_recovery_enabled(queue->device) &&\n"
        "          !kgsl_read_timestamp(queue->device, req.context_id,\n"
        "                               KGSL_TIMESTAMP_QUEUED, &req.timestamp)) {\n"
        "         const uint32_t previous = queue->fence;\n"
        "         if (previous == UINT32_MAX ? req.timestamp != 0 :\n"
        "             req.timestamp != previous && timestamp_cmp(req.timestamp, previous))\n"
        "            ret = 0;\n"
        "      }\n\n"
        "      if (ret) {\n"
        "         kgsl_syncobj_destroy(&wait_sync);\n"
        "         result = vk_device_set_lost(&queue->device->vk, \"submit failed: %s\\n\", strerror(error));\n"
        "         goto fail_submit;\n"
        "      }\n"
        "      timestamp = req.timestamp;\n"
        "   }",
        "   if (submit->bind_cmds.size == 0) {\n"
        "      const uint32_t total_cmds =\n"
        "         util_dynarray_num_elements(&submit->commands,\n"
        "                                    struct kgsl_command_object);\n"
        "      if (total_cmds > 0 && kaos_tuning_get()->pwr_hint &&\n"
        "          queue->kgsl_pwr_applied_ctx != queue->msm_queue_id) {\n"
        "         kgsl_apply_pwr_constraint(queue->device, queue->msm_queue_id);\n"
        "         queue->kgsl_pwr_applied_ctx = queue->msm_queue_id;\n"
        "      }\n"
        "      const struct kgsl_command_object *all_cmds =\n"
        "         static_cast<const struct kgsl_command_object *>(submit->commands.data);\n"
        "      const uint32_t max_kgsl_cmds = 1024;\n"
        "      uint32_t offset = 0;\n\n"
        "      do {\n"
        "         const uint32_t chunk = MIN2(total_cmds - offset, max_kgsl_cmds);\n"
        "         const bool is_first = (offset == 0);\n"
        "         const bool is_last = (offset + chunk >= total_cmds);\n\n"
        "         struct kgsl_gpu_command req = {\n"
        "            .flags = KGSL_CMDBATCH_SUBMIT_IB_LIST,\n"
        "            .cmdlist = reinterpret_cast<uintptr_t>(all_cmds + offset),\n"
        "            .cmdsize = sizeof(struct kgsl_command_object),\n"
        "            .numcmds = chunk,\n"
        "            .synclist = is_first ? reinterpret_cast<uintptr_t>(&sync) : 0,\n"
        "            .syncsize = is_first ? sizeof(sync) : 0,\n"
        "            .numsyncs = (is_first && has_sync != 0) ? 1u : 0u,\n"
        "            .context_id = queue->msm_queue_id,\n"
        "         };\n\n"
        "         if (is_last && profiling_buffer) {\n"
        "            req.flags |= KGSL_CMDBATCH_PROFILING;\n"
        "            req.objlist = reinterpret_cast<uintptr_t>(&profile_obj);\n"
        "            req.objsize = sizeof(profile_obj);\n"
        "            req.numobjs = 1;\n"
        "         }\n\n"
        "         ret = safe_ioctl(queue->device->physical_device->local_fd,\n"
        "                          IOCTL_KGSL_GPU_COMMAND, &req);\n\n"
        "         int error = ret ? errno : 0;\n"
        "         /* KGSL rejects invalid or detached contexts before queueing command\n"
        "          * work. Retry that request once, using a fresh context and preserving\n"
        "          * its wait. A timestamp from an invalid context cannot be replayed.\n"
        "          */\n"
        "         if (ret && is_first && can_replace &&\n"
        "             kgsl_record_context_fault(queue, req.context_id, error) &&\n"
        "             !(wait_sync.state == KGSL_SYNCOBJ_STATE_TS &&\n"
        "               kgsl_context_abandoned(wait_sync.queue, wait_sync.context_id)) &&\n"
        "             kgsl_replace_context(queue)) {\n"
        "            req.context_id = queue->msm_queue_id;\n"
        "            req.timestamp = 0;\n"
        "            if (kaos_tuning_get()->pwr_hint) {\n"
        "               kgsl_apply_pwr_constraint(queue->device, queue->msm_queue_id);\n"
        "               queue->kgsl_pwr_applied_ctx = queue->msm_queue_id;\n"
        "            }\n"
        "            ret = safe_ioctl(queue->device->physical_device->local_fd,\n"
        "                             IOCTL_KGSL_GPU_COMMAND, &req);\n"
        "            error = ret ? errno : 0;\n"
        "         }\n\n"
        "         /* EPROTO is a notification after queueing. Never retry that submit. */\n"
        "         if (is_last)\n"
        "            profiling_submitted = profiling_buffer && (ret == 0 || error == EPROTO);\n"
        "         if (ret && error == EPROTO && kgsl_recovery_enabled(queue->device) &&\n"
        "             !kgsl_read_timestamp(queue->device, req.context_id,\n"
        "                                  KGSL_TIMESTAMP_QUEUED, &req.timestamp)) {\n"
        "            const uint32_t previous = is_first ? queue->fence : timestamp;\n"
        "            if (previous == UINT32_MAX ? req.timestamp != 0 :\n"
        "                req.timestamp != previous && timestamp_cmp(req.timestamp, previous))\n"
        "               ret = 0;\n"
        "         }\n\n"
        "         if (ret) {\n"
        "            kgsl_syncobj_destroy(&wait_sync);\n"
        "            result = vk_device_set_lost(&queue->device->vk, \"submit failed (cmds=%u/%u): %s\\n\",\n"
        "                                        chunk, total_cmds, strerror(error));\n"
        "            goto fail_submit;\n"
        "         }\n"
        "         timestamp = req.timestamp;\n"
        "         offset += chunk;\n"
        "      } while (offset < total_cmds);\n"
        "   }",
        "chunk KGSL GPU_COMMAND submits > 1024 IBs and lazily commit KGSL PWR_HINT",
    )

    # 4. Apply kaos_tuning overrides in tu_init_dri_options() before TU_DEBUG overrides
    tu_device_cc = "src/freedreno/vulkan/tu_device.cc"
    edit_exact(
        tu_device_cc,
        '#include "util/driconf.h"\n',
        '#include "util/driconf.h"\n#include "util/kaos_tuning.h"\n',
        "include util/kaos_tuning.h in tu_device.cc",
    )
    edit_exact(
        tu_device_cc,
        "   turnip_parse_dri_options(&instance->drirc, &params);\n\n"
        "   if (TU_DEBUG(NO_CONCURRENT_BINNING))",
        "   turnip_parse_dri_options(&instance->drirc, &params);\n\n"
        "   const struct kaos_tuning *kt = kaos_tuning_get();\n"
        "   if (kt->force_cb >= 0)\n"
        "      instance->drirc.perf.allow_concurrent_binning = (kt->force_cb != 0);\n"
        "   if (kt->icache_miss >= 0)\n"
        "      instance->drirc.perf.independent_icache_miss = (kt->icache_miss != 0);\n"
        "   if (kt->cached_coherent >= 0)\n"
        "      instance->drirc.misc.override_uncached_as_cache_coherent = (kt->cached_coherent != 0);\n"
        "   if (kt->restrict_sg64 >= 0)\n"
        "      instance->drirc.misc.restrict_subgroup_size_64 = (kt->restrict_sg64 != 0);\n"
        "   if (kt->device_local_only >= 0)\n"
        "      instance->drirc.misc.expose_device_local_only_memory_type = (kt->device_local_only != 0);\n"
        "   if (kt->no_cons_lrz >= 0)\n"
        "      instance->drirc.misc.disable_conservative_lrz = (kt->no_cons_lrz != 0);\n"
        "   if (kt->no_cons_fdm >= 0)\n"
        "      instance->drirc.misc.disable_conservative_fdm_binning = (kt->no_cons_fdm != 0);\n"
        "   if (kt->autotune[0] != '\\0')\n"
        "      instance->drirc.perf.autotune_algo = const_cast<char *>(kt->autotune);\n\n"
        "   if (TU_DEBUG(NO_CONCURRENT_BINNING))",
        "apply kaos_tuning drirc overrides in tu_init_dri_options()",
    )

    print(f"apply_kaos_perf.py ({target}): done")


if __name__ == "__main__":
    main()
