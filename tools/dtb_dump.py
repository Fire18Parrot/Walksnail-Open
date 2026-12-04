#!/usr/bin/env python3
"""Dump a flattened device tree using pylibfdt."""
import sys
import libfdt

def prop_str(fdt, off, name):
    try:
        v = fdt.getprop(off, name)
    except Exception:
        return None
    try:
        return v.as_str().rstrip("\x00")
    except Exception:
        try:
            return " | ".join(v.as_stringlist())
        except Exception:
            return bytes(v).replace(b"\x00", b" | ").decode("utf-8", "replace")

def safe_first_subnode(fdt, off):
    try:
        return fdt.first_subnode(off)
    except Exception:
        return -1

def safe_next_subnode(fdt, off):
    try:
        return fdt.next_subnode(off)
    except Exception:
        return -1

def walk(fdt, off, depth=0):
    name = fdt.get_name(off)
    ind = "  " * depth
    compat = prop_str(fdt, off, "compatible")
    status = prop_str(fdt, off, "status")
    model = prop_str(fdt, off, "model")
    extra = []
    if compat: extra.append("compatible=%s" % compat)
    if status and status != "okay": extra.append("status=%s" % status)
    if model: extra.append("model=%s" % model)
    print("%s%s%s" % (ind, name, ("  [" + ", ".join(extra) + "]") if extra else ""))
    sub = safe_first_subnode(fdt, off)
    while sub >= 0:
        walk(fdt, sub, depth + 1)
        sub = safe_next_subnode(fdt, sub)

def main(path):
    data = open(path, "rb").read()
    fdt = libfdt.Fdt(data)
    walk(fdt, 0)

if __name__ == "__main__":
    main(sys.argv[1])
