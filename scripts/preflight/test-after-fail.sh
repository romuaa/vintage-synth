#!/usr/bin/env bash
# Self-test of check-after-fail.py (T-30): feeds it small made-up C++ files in a temporary
# directory and asserts pass or fail for each rule, so the check is shown to fail when broken.
# Exit 0 = every case behaved as expected.
set -uo pipefail
here=$(cd -P "$(dirname "$0")" && pwd)
t=$(mktemp -d "${TMPDIR:-/tmp}/vs-afterfail-test.XXXXXX")
trap 'rm -rf "$t"' EXIT
fails=0
# expect LABEL pass|fail  (C++ source on stdin)
expect() {
  local label=$1 want=$2 f out rc
  f=$(mktemp "$t/case.XXXXXX")
  cat > "$f"
  out=$(python3 "$here/check-after-fail.py" "$f" 2>&1); rc=$?
  if [[ $want == pass && $rc -eq 0 ]] || [[ $want == fail && $rc -eq 1 ]]; then
    echo "after-fail self-test: ok: $label ($want)"
  else
    echo "after-fail self-test: FAIL: $label expected $want, got rc=$rc: $out" >&2
    fails=$((fails + 1))
  fi
}

expect "return after FAIL" fail <<'C'
int f (int x)
{
    FAIL ("no " << x);
    return 0;
}
C
expect "return {} after FAIL(" fail <<'C'
Foo f()
{
    FAIL("no");
    return {};
}
C
expect "another statement after FAIL" fail <<'C'
void f()
{
    FAIL ("no");
    CHECK (true);
}
C
expect "multi-line message, then a statement" fail <<'C'
void f (int a)
{
    FAIL ("one "
          << a
          << " two");
    a = 1;
}
C
expect "message with parentheses and a semicolon in a string, then a statement" fail <<'C'
void f (int a)
{
    FAIL ("bad (" << g (a, (a + 1)) << "); ) here;");
    a = 1;
}
C
expect "FAIL as the last statement of the block" pass <<'C'
void f()
{
    if (x)
    {
        FAIL ("no");
    }
}
C
expect "FAIL last in a multi-line, parenthesised message" pass <<'C'
void f (int a)
{
    FAIL ("bad (" << g (a, (a + 1)) << "); ) here;"
          << "more");
}
C
expect "FAIL at the end of the file" pass <<'C'
void f() { FAIL ("no"); }
C
expect "FAIL in a line comment" pass <<'C'
void f()
{
    // FAIL ("no"); return;
    return;
}
C
expect "FAIL in a block comment" pass <<'C'
void f()
{
    /* FAIL ("no");
       more; */
    return;
}
C
expect "FAIL in a string literal" pass <<'C'
const char* s = "FAIL (\"x\"); return 1;";
void f() { s = "FAIL (x); y;"; g(); }
C
expect "FAIL in a raw string literal" pass <<'C'
const char* s = R"x(FAIL ("a"); b();)x";
C
expect "FAIL_CHECK followed by code" pass <<'C'
void f()
{
    FAIL_CHECK ("no");
    return;
}
C
expect "SUCCEED, WARN, INFO followed by code" pass <<'C'
void f()
{
    SUCCEED ("ok");
    WARN ("w");
    INFO ("i");
    return;
}
C
expect "identifier containing FAIL" pass <<'C'
void f()
{
    MY_FAIL ("no");
    FAILED ("no");
    FAIL_X (1);
    return;
}
C
expect "braceless if body then code" pass <<'C'
int f (bool bad)
{
    if (bad)
        FAIL ("no");
    return 1;
}
C
expect "braceless else body then code" pass <<'C'
int f (bool bad)
{
    if (! bad) g(); else FAIL ("no");
    return 1;
}
C
expect "FAIL after an if-else chain is still unconditional" fail <<'C'
int f (bool bad)
{
    if (bad) g();
    FAIL ("no");
    return 1;
}
C
expect "FAIL then else (continues an if)" pass <<'C'
void f()
{
    if (a) FAIL ("a"); else g();
}
C
expect "comment between FAIL and the closing brace" pass <<'C'
void f()
{
    FAIL ("no"); // the end
    /* more */
}
C
expect "comment between FAIL and a following statement" fail <<'C'
void f()
{
    FAIL ("no"); // the end
    /* more */
    return;
}
C
expect "digit separator before FAIL" fail <<'C'
void f() { int n = 1'000; FAIL ("a'b"); n = 2; }
C

if [[ $fails -gt 0 ]]; then
  echo "after-fail self-test: $fails case(s) FAILED" >&2
  exit 1
fi
echo "after-fail self-test: all cases passed"
