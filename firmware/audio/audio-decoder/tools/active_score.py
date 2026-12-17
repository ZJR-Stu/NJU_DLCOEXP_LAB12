"""active_score.py —— 打印 src/config/active_score.h 里当前选中的乐谱源文件路径。

存在的原因：Makefile.board 里不能内联这段 Python —— '#' 在 make 里是注释起始符，
`#include` 会把 $(shell ...) 的右括号一起吃掉，报 "unterminated call to function"。
"""
import pathlib
import re

HEADER = pathlib.Path("src/config/active_score.h")
m = re.search(r'^\s*#include\s+"(score_\w+)\.h"', HEADER.read_text(encoding="utf-8"), re.M)
print(f"src/config/{m.group(1)}.c" if m else "")
