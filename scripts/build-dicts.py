#!/usr/bin/env python3
"""Build offline CZ/EN dictionary files for AutoLayout from Hunspell dicts."""

from __future__ import annotations

import argparse
import json
import subprocess
import sys
from collections import defaultdict
from pathlib import Path

CZ_STRIP_MAP = str.maketrans(
    "áčďéěíňóřšťúůýžÁČĎÉĚÍŇÓŘŠŤÚŮÝŽ",
    "acdeeinorstuuyzacdeeinorstuuyz",
)


def read_aff_encoding(aff_path: Path) -> str:
    """Read Hunspell SET directive from .aff file."""
    with aff_path.open("rb") as f:
        for raw_line in f:
            line = raw_line.decode("ascii", errors="ignore").strip()
            if line.startswith("SET "):
                enc = line.split(None, 1)[1].strip()
                if enc.upper() in {"ISO8859-2", "ISO-8859-2"}:
                    return "iso8859-2"
                if enc.upper() in {"ISO8859-1", "ISO-8859-1"}:
                    return "iso8859-1"
                return enc.lower()
    return "utf-8"


def run_unmunch(unmunch_bin: str, dic_path: Path, aff_path: Path, encoding: str) -> list[str]:
    """Expand a Hunspell dictionary into individual words."""
    proc = subprocess.run(
        [unmunch_bin, str(dic_path), str(aff_path)],
        capture_output=True,
        check=False,
    )
    if proc.returncode != 0 and not proc.stdout:
        raise RuntimeError(
            f"unmunch failed ({proc.returncode}) for {dic_path}: "
            f"{proc.stderr.decode('utf-8', errors='replace')}"
        )
    text = proc.stdout.decode(encoding, errors="ignore")
    return text.splitlines()


def is_valid_cz_word(word: str) -> bool:
    if len(word) < 2 or len(word) > 22:
        return False
    if word[0].isupper():
        return False
    return word.isalpha() and word.islower()


def is_title_cased_cz_word(word: str) -> bool:
    if len(word) < 2 or len(word) > 22:
        return False
    return word.isalpha() and word[0].isupper() and word[1:].islower()


def is_valid_en_word(word: str) -> bool:
    if len(word) < 3 or len(word) > 22:
        return False
    if word[0].isupper():
        return False
    return word.isascii() and word.isalpha() and word.islower()


def main() -> int:
    parser = argparse.ArgumentParser(description="Build offline AutoLayout dictionaries")
    parser.add_argument("--cs-dic", required=True, type=Path)
    parser.add_argument("--cs-aff", required=True, type=Path)
    parser.add_argument("--en-dic", required=True, type=Path)
    parser.add_argument("--en-aff", required=True, type=Path)
    parser.add_argument("--unmunch", default="unmunch")
    parser.add_argument("--out-dir", required=True, type=Path)
    args = parser.parse_args()

    args.out_dir.mkdir(parents=True, exist_ok=True)

    cs_enc = read_aff_encoding(args.cs_aff)
    en_enc = read_aff_encoding(args.en_aff)

    # --- Czech ---
    cs_words = run_unmunch(args.unmunch, args.cs_dic, args.cs_aff, cs_enc)
    groups: dict[str, set[str]] = defaultdict(set)
    proper_noun_forms: dict[str, set[str]] = defaultdict(set)
    cz_diacritic_words: set[str] = set()
    cz_plain_words: set[str] = set()

    for raw in cs_words:
        word = raw.strip()
        if is_valid_cz_word(word):
            ascii_form = word.translate(CZ_STRIP_MAP)
            if not ascii_form.isascii():
                continue
            groups[ascii_form].add(word)
            if word != ascii_form:
                cz_diacritic_words.add(word)
            else:
                cz_plain_words.add(word)
        elif is_title_cased_cz_word(word):
            # Track title-cased proper nouns strictly to suppress colliding lowercase
            # forced diacritics (e.g. "Praze" suppressing "praze" -> "praže"), without
            # introducing foreign names (e.g. "Irene", "Sherlock") into CZ lexicons.
            lower = word.lower()
            ascii_form = lower.translate(CZ_STRIP_MAP)
            if ascii_form.isascii():
                proper_noun_forms[ascii_form].add(lower)

    cz_ascii_to_diac: list[tuple[str, str]] = []
    cz_ambiguous_ascii: list[str] = []
    for ascii_form, forms in groups.items():
        all_forms = forms | proper_noun_forms.get(ascii_form, set())
        if ascii_form in all_forms:
            # Plain ASCII form exists in Czech dictionary (including proper nouns);
            # avoid ambiguous forced diacritics.
            continue
        if len(all_forms) == 1:
            diac = next(iter(forms))
            cz_ascii_to_diac.append((ascii_form, diac))
        elif len(all_forms) > 1:
            cz_ambiguous_ascii.append(ascii_form)

    # Sort strictly by UTF-8 byte order to match C++ std::string_view::operator<.
    cz_ascii_to_diac.sort(key=lambda item: item[0].encode("utf-8"))
    sorted_cz_plain = sorted(cz_plain_words, key=lambda s: s.encode("utf-8"))
    sorted_cz_diac = sorted(cz_diacritic_words, key=lambda s: s.encode("utf-8"))
    sorted_cz_ambig = sorted(cz_ambiguous_ascii, key=lambda s: s.encode("utf-8"))

    with (args.out_dir / "cz_ascii_to_diacritics.tsv").open("w", encoding="utf-8") as f:
        for ascii_form, diac in cz_ascii_to_diac:
            f.write(f"{ascii_form}\t{diac}\n")

    with (args.out_dir / "cz_plain.txt").open("w", encoding="utf-8") as f:
        for word in sorted_cz_plain:
            f.write(f"{word}\n")

    with (args.out_dir / "cz_diacritic_words.txt").open("w", encoding="utf-8") as f:
        for word in sorted_cz_diac:
            f.write(f"{word}\n")

    with (args.out_dir / "cz_ambiguous_ascii.txt").open("w", encoding="utf-8") as f:
        for word in sorted_cz_ambig:
            f.write(f"{word}\n")

    # --- English ---
    en_words_raw = run_unmunch(args.unmunch, args.en_dic, args.en_aff, en_enc)
    en_words: set[str] = set()
    for raw in en_words_raw:
        word = raw.strip()
        if is_valid_en_word(word):
            en_words.add(word)

    sorted_en = sorted(en_words, key=lambda s: s.encode("utf-8"))
    with (args.out_dir / "en_words.txt").open("w", encoding="utf-8") as f:
        for word in sorted_en:
            f.write(f"{word}\n")

    stats = {
        "cs_encoding": cs_enc,
        "en_encoding": en_enc,
        "cz_ascii_to_diacritics": len(cz_ascii_to_diac),
        "cz_ambiguous_ascii": len(sorted_cz_ambig),
        "cz_plain": len(sorted_cz_plain),
        "cz_diacritic_words": len(sorted_cz_diac),
        "en_words": len(sorted_en),
    }
    (args.out_dir / "stats.json").write_text(json.dumps(stats, indent=2) + "\n", encoding="utf-8")
    print(json.dumps(stats, indent=2))
    return 0


if __name__ == "__main__":
    sys.exit(main())
