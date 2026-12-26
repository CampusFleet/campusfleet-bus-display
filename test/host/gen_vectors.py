#!/usr/bin/env python3
"""Turns docs/test-vectors/provision-v1.json into a C header for the host tests.

Usage: gen_vectors.py <provision-v1.json> <vectors.h>
"""
import json
import sys


def c_str(s: str) -> str:
    out = []
    for ch in s:
        o = ord(ch)
        if ch == "\\":
            out.append("\\\\")
        elif ch == '"':
            out.append('\\"')
        elif ch == "\n":
            out.append("\\n")
        elif 0x20 <= o <= 0x7E:
            out.append(ch)
        elif o < 0x100:
            out.append("\\%03o" % o)  # octal: never swallows the next character
        else:
            raise ValueError("non-Latin-1 character in the vectors: %r" % ch)
    return '"' + "".join(out) + '"'


def main(src: str, dst: str) -> None:
    with open(src, encoding="utf-8") as f:
        v = json.load(f)

    lines = [
        "/* Generated from docs/test-vectors/provision-v1.json by test/host/gen_vectors.py. Do not edit. */",
        "#pragma once",
        "#include <stddef.h>",
        "#include <stdint.h>",
        "",
        "#define V_CRC32_INPUT %s" % c_str(v["crc32"]["input_ascii"]),
        "#define V_CRC32_VALUE %du" % v["crc32"]["value"],
        "",
        "typedef struct { const char *hex; const char *text; } v_b64_t;",
        "static const v_b64_t V_B64URL[] = {",
    ]
    for item in v["base64url"]:
        lines.append("    {%s, %s}," % (c_str(item["hex"]), c_str(item["text"])))
    lines += ["};", "static const char *const V_B64URL_INVALID[] = {"]
    for text in v["base64url_invalid"]:
        lines.append("    %s," % c_str(text))
    lines += ["};", ""]

    for name, value in v["keys"].items():
        lines.append("#define V_KEYS_%s %s" % (name.upper(), c_str(value)))
    lines.append("")

    p = v["provision"]
    for name, value in p.items():
        macro = "V_PROVISION_%s" % name.upper()
        if isinstance(value, bool):
            raise ValueError("unexpected boolean in provision vectors")
        if isinstance(value, int):
            lines.append("#define %s %dull" % (macro, value))
        else:
            lines.append("#define %s %s" % (macro, c_str(value)))
    lines.append("")

    lines += ["typedef struct { uint64_t block; const char *token; const char *code; } v_token_t;",
              "static const v_token_t V_TOKENS[] = {"]
    for t in v["tokens"]:
        lines.append("    {%dull, %s, %s}," % (t["block"], c_str(t["token"]), c_str(t["code"])))
    lines += ["};", ""]

    for name, value in v["frames"].items():
        lines.append("#define V_FRAME_%s %s" % (name.upper(), c_str(value)))
    lines.append("")

    text = "\n".join(lines)
    try:
        with open(dst, encoding="utf-8") as f:
            if f.read() == text:
                return
    except FileNotFoundError:
        pass
    with open(dst, "w", encoding="utf-8") as f:
        f.write(text)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(sys.argv[1], sys.argv[2])
