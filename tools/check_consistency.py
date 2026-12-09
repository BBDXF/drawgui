#!/usr/bin/env python3
"""Verify the builtin theme covers every token themes/schema.toml declares.

design.md section 5.7.7 (C4 - consistency check): the schema is the single
source of truth, and this is the CI gate that a hand-authored theme.json has
not silently drifted from it - stonegui's four-file token drift, reborn as
"the schema grew a token and nobody's theme.json got it", is exactly the
failure mode this catches.

Two directions are both checked, because either alone misses half the bug:

  MISSING  a schema token absent from the builtin theme's base/variants -
           dg::load_theme() would report this at runtime (design.md section
           5.7.5's "unknown token name" rule reads the other direction too:
           a theme MUST supply every token the schema promises exists), but
           catching it at CI time is cheaper than at first run.
  UNKNOWN  a theme.json key that names no schema token at all - the loader
           itself rejects this too (it is the direction 5.7.5 states
           explicitly: "未知 token 名 -> 加载失败"), checked here again so a
           CI failure names the exact bad key without needing a build first.

This is deliberately a SEPARATE, small, dependency-free script rather than a
mode of tools/gen_theme.py: it reasons about DATA (a theme.json instance)
against a SCHEMA (compile-time contract) - the exact two-sides-of-one-line
distinction design.md section 5.7.1 draws - and keeping them in different
files is what keeps that line visible rather than blurred into one script
that does both jobs.

Usage:
  python3 tools/check_consistency.py
"""

from __future__ import annotations

import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))

from gen_theme import BUILTIN_JSON_RELPATH, TOML_RELPATH, GenError, load_definitions  # noqa: E402


def check_stylesheet_doc(root: Path) -> list[str]:
    """Every CSS property the style parser accepts must appear (in backticks) in both
    doc/reference/stylesheet pages, so the reference cannot drift from the parser."""
    import re

    src = (root / "src" / "style" / "style.cpp").read_text(encoding="utf-8")
    start = src.index("bool parse_declaration(")
    body = src[start : src.index("return ok ? true : fail();", start)]
    names = sorted(set(re.findall(r'name == "([a-z-]+)"', body)))
    problems = []
    for page in ("stylesheet.md", "stylesheet.zh-CN.md"):
        path = root / "doc" / "reference" / page
        text = path.read_text(encoding="utf-8") if path.exists() else ""
        for name in names:
            if f"`{name}`" not in text:
                problems.append(f"doc/reference/{page} does not document stylesheet property '{name}'")
    return problems


def check_component_doc(root: Path) -> list[str]:
    """Every CSS class / part name the built-in components register must appear in
    doc/reference/components-styling*.md as `.name`.

    Extraction rule: in src/abi/*.cpp and src/app/**/*.cpp, take every lowercase
    quoted string on a line that calls node_set_class / node_add_class / add_class /
    style_part / editor_part / mk / label / child, or assigns `cls = "..."`, and split
    it on spaces (a class list); plus every `"dg-..."` literal anywhere there and in
    bindings/quickjs/js. The bare prefix "dg-" is ignored."""
    import re

    calls = re.compile(r"\b(node_set_class|node_add_class|add_class|style_part|editor_part|mk|label|child)\(|\bcls\s*\+?=\s*\"")
    names: set[str] = set()
    files = [p for p in (root / "src" / "abi").glob("*.cpp") if "generated" not in p.name]
    files += [p for p in (root / "src" / "app").rglob("*.cpp")]
    for path in files:
        for line in path.read_text(encoding="utf-8").splitlines():
            if calls.search(line):
                for m in re.finditer(r'"([a-z][a-z0-9 -]*)"', line):
                    names.update(m.group(1).split())
    for path in files + [root / "bindings" / "quickjs" / "js" / "drawgui.js"]:
        for m in re.finditer(r'"(dg-[a-z0-9-]+(?: [a-z0-9-]+)*)', path.read_text(encoding="utf-8")):
            names.update(m.group(1).split())
    names.discard("dg-")
    problems = []
    for page in ("components-styling.md", "components-styling.zh-CN.md"):
        path = root / "doc" / "reference" / page
        text = path.read_text(encoding="utf-8") if path.exists() else ""
        for name in sorted(names):
            if f".{name}" not in text:
                problems.append(f"doc/reference/{page} does not mention component class/part '.{name}'")
    return problems


def main(argv: list[str]) -> int:
    del argv
    root = Path(__file__).resolve().parent.parent
    toml_path = root / TOML_RELPATH
    json_path = root / BUILTIN_JSON_RELPATH

    try:
        defs = load_definitions(toml_path)
    except GenError as exc:
        print(f"error: {exc}", file=sys.stderr)
        return 2

    try:
        theme = json.loads(json_path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError) as exc:
        print(f"error: {json_path}: {exc}", file=sys.stderr)
        return 2

    base = theme.get("base", {})
    variants = theme.get("variants", {})
    if not isinstance(variants, dict) or not variants:
        print(f"error: {json_path}: 'variants' must be a non-empty object", file=sys.stderr)
        return 2

    problems: list[str] = check_stylesheet_doc(root) + check_component_doc(root)

    int_tokens = {tok.name for tok in defs.tokens if tok.type in ("int", "string")}
    color_tokens = {tok.name for tok in defs.tokens if tok.type == "color"}

    missing_int = sorted(int_tokens - set(base))
    for name in missing_int:
        problems.append(f"schema token '{name}' (type int) is missing from theme.json's 'base'")

    unknown_base = sorted(set(base) - int_tokens)
    for name in unknown_base:
        problems.append(f"theme.json's 'base' names '{name}', which is not a schema int token")

    for variant_name, values in sorted(variants.items()):
        if not isinstance(values, dict):
            problems.append(f"variant '{variant_name}' must be an object")
            continue
        missing_color = sorted(color_tokens - set(values))
        for name in missing_color:
            problems.append(
                f"schema token '{name}' (type color) is missing from theme.json's "
                f"variant '{variant_name}'"
            )
        unknown_color = sorted(set(values) - color_tokens)
        for name in unknown_color:
            problems.append(
                f"theme.json's variant '{variant_name}' names '{name}', which is not "
                f"a schema color token"
            )

    if problems:
        for problem in problems:
            print(f"error: {problem}", file=sys.stderr)
        print(
            f"error: {json_path.relative_to(root)} disagrees with "
            f"{toml_path.relative_to(root)} on {len(problems)} token(s)",
            file=sys.stderr,
        )
        return 1

    print(
        f"{len(defs.tokens)} schema tokens; {json_path.relative_to(root)} covers all of "
        f"them across {len(variants)} variant(s) ({', '.join(sorted(variants))})"
    )
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
