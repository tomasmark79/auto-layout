#!/usr/bin/env python3
"""Run large-text corpus benchmarks against auto-layout --replay."""

from __future__ import annotations

import json
import subprocess
import sys
from collections import Counter
from pathlib import Path

CZ_TO_ASCII = str.maketrans(
    "áčďéěíňóřšťúůýžÁČĎÉĚÍŇÓŘŠŤÚŮÝŽ",
    "acdeeinorstuuyzacdeeinorstuuyz",
)

CZ_TO_CZENGLISH = str.maketrans(
    "ťěščřžýáíéúů",
    "1234567890[;",
)


def run_replay(binary: str, text: str, layout: str) -> dict:
    proc = subprocess.run(
        [binary, "--replay", "-", "--replay-layout", layout],
        input=text,
        text=True,
        capture_output=True,
        check=True,
    )
    return json.loads(proc.stdout)


def print_top(label: str, counter: Counter[str], limit: int = 20) -> None:
    if not counter:
        print(f"  {label}: (none)")
        return
    print(f"  {label} (top {limit}):")
    for item, count in counter.most_common(limit):
        print(f"    {count:4d}x  {item}")


def main() -> int:
    binary = sys.argv[1] if len(sys.argv) > 1 else "./build/builddir-debug/auto-layout"
    en_text = Path("tests/corpora/en_story.txt").read_text(encoding="utf-8")
    cz_text = Path("tests/corpora/cz_story.txt").read_text(encoding="utf-8")

    # Scenario A: EN story on US layout
    res_a = run_replay(binary, en_text, "us")
    a_tokens = res_a["total_tokens"]
    a_edits = Counter()
    a_switches = Counter()
    for d in res_a["decisions"]:
        if d["planned_edit"] is not None:
            a_edits[f'{d["token"]} -> {d["planned_edit"]}'] += 1
        if d["target_layout"] != d["active_layout"]:
            a_switches[f'{d["token"]} ({d["detected_lang"]})'] += 1
    print(f"\n=== Scenario A: EN on us ({a_tokens} tokens) ===")
    print(f"  false_edits:    {sum(a_edits.values())} ({100.0 * sum(a_edits.values()) / max(1, a_tokens):.3f}%)")
    print(f"  false_switches: {sum(a_switches.values())} ({100.0 * sum(a_switches.values()) / max(1, a_tokens):.3f}%)")
    print_top("false_edits", a_edits)
    print_top("false_switches", a_switches)

    # Scenario B: CZ story (with diacritics) on cze layout
    res_b = run_replay(binary, cz_text, "cze")
    b_tokens = res_b["total_tokens"]
    b_edits = Counter()
    b_switches = Counter()
    for d in res_b["decisions"]:
        if d["planned_edit"] is not None:
            b_edits[f'{d["token"]} -> {d["planned_edit"]}'] += 1
        if d["target_layout"] != d["active_layout"]:
            b_switches[f'{d["token"]} ({d["detected_lang"]})'] += 1
    print(f"\n=== Scenario B: CZ on cze ({b_tokens} tokens) ===")
    print(f"  false_edits:    {sum(b_edits.values())} ({100.0 * sum(b_edits.values()) / max(1, b_tokens):.3f}%)")
    print(f"  false_switches: {sum(b_switches.values())} ({100.0 * sum(b_switches.values()) / max(1, b_tokens):.3f}%)")
    print_top("false_edits", b_edits)
    print_top("false_switches", b_switches)

    # Reference original tokens for C and D
    ref_tokens = [d["token"] for d in res_b["decisions"]]

    # Scenario C: CZ stripped to ASCII on US layout
    cz_ascii = cz_text.translate(CZ_TO_ASCII)
    res_c = run_replay(binary, cz_ascii, "us")
    c_correct = 0
    c_wrong = Counter()
    for ref, d in zip(ref_tokens, res_c["decisions"]):
        if d["planned_edit"] is not None:
            if d["planned_edit"] == ref:
                c_correct += 1
            else:
                c_wrong[f'{d["token"]} -> {d["planned_edit"]} (expected {ref})'] += 1
    c_total_edits = c_correct + sum(c_wrong.values())
    print(f"\n=== Scenario C: CZ ASCII on us ({len(res_c['decisions'])} tokens) ===")
    print(f"  edits: {c_total_edits}, correct: {c_correct}, precision: {100.0 * c_correct / max(1, c_total_edits):.2f}%")
    print_top("wrong_edits", c_wrong)

    # Scenario D: CZ typed on US via czenglish physical keys
    cz_cze = cz_text.translate(CZ_TO_CZENGLISH)
    res_d = run_replay(binary, cz_cze, "us")
    d_correct = 0
    d_wrong = Counter()
    for ref, d in zip(ref_tokens, res_d["decisions"]):
        if d["planned_edit"] is not None:
            if d["planned_edit"] == ref:
                d_correct += 1
            else:
                d_wrong[f'{d["token"]} -> {d["planned_edit"]} (expected {ref})'] += 1
    d_total_edits = d_correct + sum(d_wrong.values())
    print(f"\n=== Scenario D: czenglish on us ({len(res_d['decisions'])} tokens) ===")
    print(f"  edits: {d_total_edits}, correct: {d_correct}, precision: {100.0 * d_correct / max(1, d_total_edits):.2f}%")
    print_top("wrong_edits", d_wrong)

    return 0


if __name__ == "__main__":
    raise SystemExit(main())
