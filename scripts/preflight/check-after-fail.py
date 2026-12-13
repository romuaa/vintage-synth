#!/usr/bin/env python3
"""No statement straight after Catch2's FAIL (T-30).

MSVC can call code that follows a Catch2 `FAIL (...)` in the same block unreachable (warning C4702, an
error in the Windows builds); Clang and GCC say nothing. This check reads C++ files and reports, as
`file:line: ...`, every `FAIL (...)` statement whose closing `;` is followed (whitespace and comments
skipped) by anything other than `}`.

    check-after-fail.py FILE...      check the given files; exit 1 if any hit
    check-after-fail.py              read NUL-separated file names on stdin (docs-check.sh)

Matches: the identifier FAIL exactly (not FAIL_CHECK, SUCCEED, WARN, INFO, MY_FAIL), followed by
`(` with or without space; the message may span lines and contain parentheses, string and character
literals (also raw strings) and `<<`. FAIL inside a comment or a string literal is not a match.

Known limits (by design, none of them occurs in the current sources):
  * A FAIL that is the braceless body of `if (...)`, `else`, `for (...)` or `while (...)` is NOT
    flagged: the code after it is reachable (this is the form the engineering notes prescribe).
    Anything else, including FAIL inside a `switch` case or after a label, is judged by the next
    token alone.
  * `else`, `case` and `default` after the `;` are NOT flagged: they continue an if or start a new
    label, so the code after them is reachable.
  * Macros that expand to FAIL are not followed; no preprocessing is done.
"""
import re
import sys

IDENT = re.compile(r"[A-Za-z_][A-Za-z0-9_]*")
NUMBER = re.compile(r"[0-9][0-9A-Za-z_.']*")
RAW = re.compile(r'(?:u8|u|U|L)?R"([^ ()\\\t\v\f\n]{0,16})\(')


def skip_trivia(s, i):
    """Skip whitespace and comments; return the index of the next token (or len(s))."""
    n = len(s)
    while i < n:
        c = s[i]
        if c.isspace():
            i += 1
        elif s.startswith("//", i):
            j = s.find("\n", i)
            i = n if j < 0 else j + 1
            # a backslash-continued line comment continues; rare, handled below
            while j > 0 and s[j - 1] == "\\" and i < n:
                j = s.find("\n", i)
                i = n if j < 0 else j + 1
        elif s.startswith("/*", i):
            j = s.find("*/", i + 2)
            i = n if j < 0 else j + 2
        else:
            break
    return i


def skip_literal(s, i):
    """s[i] starts a string or character literal (or a raw string); return the index after it."""
    n = len(s)
    m = RAW.match(s, i)
    if m:
        end = s.find(")" + m.group(1) + '"', m.end())
        return n if end < 0 else end + len(m.group(1)) + 2
    while i < n and s[i] not in "\"'":
        i += 1  # encoding prefix
    q = s[i]
    i += 1
    while i < n and s[i] != q and s[i] != "\n":
        i += 2 if s[i] == "\\" else 1
    return i + 1


def tokens(s):
    """Yield (kind, text, index): kind is 'id', 'lit' (string, char, number) or 'p' (one punctuation char)."""
    i, n = 0, len(s)
    while True:
        i = skip_trivia(s, i)
        if i >= n:
            return
        c = s[i]
        m = RAW.match(s, i)
        if m:
            j = skip_literal(s, i)
            yield "lit", s[i:j], i
            i = j
            continue
        if c.isdigit():
            m = NUMBER.match(s, i)
            yield "lit", m.group(), i
            i = m.end()
            continue
        m = IDENT.match(s, i)
        if m:
            # an encoding prefix glued to a literal
            if m.end() < n and s[m.end()] in "\"'" and m.group() in ("u8", "u", "U", "L"):
                j = skip_literal(s, i)
                yield "lit", s[i:j], i
                i = j
                continue
            yield "id", m.group(), i
            i = m.end()
            continue
        if c in "\"'":
            j = skip_literal(s, i)
            yield "lit", s[i:j], i
            i = j
            continue
        yield "p", c, i
        i += 1


def braceless_body(toks, k):
    """True when toks[k] is the body of a braceless if / else / for / while."""
    if k == 0:
        return False
    kind, text, _ = toks[k - 1]
    if kind == "id" and text == "else":
        return True
    if text != ")":
        return False
    depth, j = 0, k - 1
    while j >= 0:
        if toks[j][1] == ")":
            depth += 1
        elif toks[j][1] == "(":
            depth -= 1
            if depth == 0:
                break
        j -= 1
    return j > 0 and toks[j - 1][0] == "id" and toks[j - 1][1] in ("if", "for", "while")


def check_text(s):
    """Return a list of (line, message) for one file's text."""
    toks = list(tokens(s))
    hits = []
    k = 0
    while k < len(toks):
        kind, text, pos = toks[k]
        if not (kind == "id" and text == "FAIL" and k + 1 < len(toks) and toks[k + 1][1] == "("):
            k += 1
            continue
        # a member or qualified name (x.FAIL, ns::FAIL) or a #define of the macro is not the macro call
        if k > 0 and toks[k - 1][1] in (".", ">", ":", "define"):
            if toks[k - 1][1] != ">" or (k > 1 and toks[k - 2][1] == "-"):
                k += 1
                continue
        if braceless_body(toks, k):
            k += 1
            continue
        depth, j = 0, k + 1
        while j < len(toks):
            if toks[j][1] == "(" and toks[j][0] == "p":
                depth += 1
            elif toks[j][1] == ")" and toks[j][0] == "p":
                depth -= 1
                if depth == 0:
                    break
            j += 1
        if depth != 0 or j + 1 >= len(toks) or toks[j + 1][1] != ";":
            k += 1
            continue
        line = s.count("\n", 0, pos) + 1
        if j + 2 < len(toks):
            nk, nt, npos = toks[j + 2]
            if not (nt == "}" or (nk == "id" and nt in ("else", "case", "default"))):
                nline = s.count("\n", 0, npos) + 1
                hits.append((line, "statement after FAIL (...) (line %d: '%s'); MSVC can report it as unreachable (C4702)"
                             % (nline, s[npos:npos + 30].split("\n")[0].rstrip())))
        k = j + 2
    return hits


def main(argv):
    if argv:
        files = argv
    else:
        files = [f for f in sys.stdin.buffer.read().decode("utf-8", "replace").split("\0") if f]
    bad = 0
    for f in files:
        with open(f, encoding="utf-8", errors="replace") as fh:
            text = fh.read()
        for line, msg in check_text(text):
            print("%s:%d: %s" % (f, line, msg))
            bad += 1
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
