#!/usr/bin/env python3
"""docs/USER_GUIDE.md（ユーザーガイドの正本）を確かめる。

    python3 scripts/build_guide.py          # 確かめて、Web 版の場所を表示する
    python3 scripts/build_guide.py --check  # 同じ（CI 用。問題があれば終了コード 1）

Web 版（https://cheebow.info/AudioPlugins/fmlume/guide.html）は、2026-12 から
シリーズの公式サイトの道具が、この Markdown から作る（シリーズで共通の見た目）。
site/guide.html は、旧 URL（GitHub Pages）からの転送のページなので、ここでは書き出さない。

確かめること: 題名（#）が 1 つ、見出しは ## と ### まで（Web 版の目次とアンカー s1、s1-2 … は
章の順番から作るので、章を足すときは後ろに足すとリンクが変わらない）、画像のファイルがある。
"""
import re
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "docs" / "USER_GUIDE.md"
WEB = "https://cheebow.info/AudioPlugins/fmlume/guide.html"


def problems(md: str):
    found = []
    titles = [line for line in md.splitlines() if line.startswith("# ")]
    if len(titles) != 1:
        found.append("題名（# で始まる行）は 1 つだけにする")
    in_code = False
    for n, line in enumerate(md.splitlines(), 1):
        if line.startswith("```"):
            in_code = not in_code
        if in_code:
            continue
        if line.startswith("####"):
            found.append("%d 行: 見出しは ## と ### まで" % n)
        for path in re.findall(r"!\[[^\]]*\]\(([^)\s]+)\)", line):
            if not (SRC.parent / path).resolve().is_file():
                found.append("%d 行: 画像がない: %s" % (n, path))
    return found


def main() -> int:
    found = problems(SRC.read_text(encoding="utf-8"))
    for p in found:
        print("docs/USER_GUIDE.md: " + p, file=sys.stderr)
    if found:
        return 1
    print("docs/USER_GUIDE.md: OK（Web 版は %s。シリーズの公式サイトの道具が作る）" % WEB)
    return 0


if __name__ == "__main__":
    sys.exit(main())
