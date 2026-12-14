#!/usr/bin/env python3
"""
Install and wire u_gralloc_qtigralloc.c (U_GRALLOC_TYPE_QTIGRALLOC4) into Mesa's u_gralloc.
Runs after add_aimapper_gralloc.py so AIMapper5 is tried first on API 35+ vendors,
falling cleanly through to QTI Gralloc 4 on Vendor API 34 devices (iQOO 12).
Idempotent.
"""
import os
import shutil
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
SRC_NAME = "u_gralloc_qtigralloc.c"
SRC_PATH = os.path.join(HERE, "qtigralloc", SRC_NAME)
GRALLOC_DIR = "src/util/u_gralloc"


def edit(path, old, new, what):
    with open(path, "r") as f:
        content = f.read()
    if new in content:
        print(f"  {path}: {what} already applied")
        return
    if old not in content:
        sys.exit(f"FATAL: {path}: anchor absent for {what}")
    with open(path, "w") as f:
        f.write(content.replace(old, new, 1))
    print(f"  {path}: {what} applied")


if not os.path.exists(SRC_PATH):
    sys.exit(f"FATAL: missing {SRC_PATH}")

shutil.copyfile(SRC_PATH, os.path.join(GRALLOC_DIR, SRC_NAME))
print(f"  {GRALLOC_DIR}/{SRC_NAME}: installed")

edit(
    os.path.join(GRALLOC_DIR, "meson.build"),
    "  'u_gralloc_qcom.c',\n",
    "  'u_gralloc_qcom.c',\n  'u_gralloc_qtigralloc.c',\n",
    "meson source list",
)

edit(
    os.path.join(GRALLOC_DIR, "u_gralloc.h"),
    "   U_GRALLOC_TYPE_CROS,",
    "   U_GRALLOC_TYPE_QTIGRALLOC4,\n   U_GRALLOC_TYPE_CROS,",
    "u_gralloc_type enum",
)

edit(
    os.path.join(GRALLOC_DIR, "u_gralloc_internal.h"),
    "extern struct u_gralloc *u_gralloc_qcom_create(void);",
    "extern struct u_gralloc *u_gralloc_qtigralloc_create(void);\n"
    "extern struct u_gralloc *u_gralloc_qcom_create(void);",
    "create() declaration",
)

edit(
    os.path.join(GRALLOC_DIR, "u_gralloc.c"),
    "   {.type = U_GRALLOC_TYPE_LIBDRM, .create = u_gralloc_libdrm_create},",
    "   {.type = U_GRALLOC_TYPE_QTIGRALLOC4, .create = u_gralloc_qtigralloc_create},\n"
    "   {.type = U_GRALLOC_TYPE_LIBDRM, .create = u_gralloc_libdrm_create},",
    "backend selection table",
)

print("add_qtigralloc4_backend.py: done")
