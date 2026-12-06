#!/usr/bin/env python3
"""Check the output of crash_fpwalk_test run in a Darling guest.

  check.py RESULT_DIR [--self-test]

RESULT_DIR holds <case>.<mode>.out / .err / .rc for every case of crash_fpwalk_test and the modes
  off      neither variable set
  fpwalk   DARLING_CRASH_FPWALK=1
  trace    DARLING_ABORT_TRACE=1
  info     DARLING_CRASH_INFO=1 (case info only)
(a mode that is not in the directory is not checked). The guest is started by the person running the test, the way
tests/crash-report/run.py does it; every case is one process. What the program printed before it crashed (EXPECT lines,
computed with dladdr) is the oracle:

  * off: no frame line, no abort trace block, no crash report;
  * fpwalk: exactly one crash report whose block holds the five v1 lines and then frame lines; the symbols of
    "EXPECT chain" appear in the frame lines in that order, each in the image and at the offset dladdr gave; the
    "frames end:" line holds the "EXPECT end" text (cases with a broken frame-pointer chain); the exit status equals
    the one with the mode off (the diagnostic never changes how the process dies);
  * trace: for the cases that go through an abort path, one "darling abort trace" block with the expected "what"
    line and the chain, and again the same exit status;
  * info (case info): inside the one crash report, one "crash info" line for exactly the messages of "EXPECT info", from the
    image of "EXPECT infoimage", at words 1, 2 and 6, and none containing an "EXPECT noinfo" text.
Exit status 0 only if everything passes. --self-test runs only the checks of the checker (no guest needed).
"""
import os
import re
import sys

BEGIN, END = "=== darling crash report v1 ===", "=== end darling crash report ==="
TBEGIN, TEND = "=== darling abort trace ===", "=== end darling abort trace ==="
FRAME = re.compile(r"^frame (\d+)( pc| lr)?: (.*?)\+0x([0-9a-fA-F]+)(?: \((.*)\+0x([0-9a-fA-F]+)\))?$")
NOIMG = re.compile(r"^frame (\d+)( pc| lr)?: no image, address 0x[0-9a-fA-F]+$")

CASES = ["abort", "payload", "assert", "stackchk", "tail", "info", "dispatch", "trap", "null", "thread", "fp0", "fpodd", "fpfar", "fphigh", "fploop", "overflow", "wild"]
# the abort paths and what the trace block must say; the other cases raise their signal by themselves
TRACE_WHAT = {
    "abort": "abort",
    "tail": "abort",
    "assert": "abort",
    "stackchk": "__abort",
    "dispatch": "libdispatch crash: BUG IN CLIENT OF LIBDISPATCH: Unbalanced call to dispatch_group_leave()",
    "info": "abort",
    "payload": "abort_with_payload: namespace 7 code 42 flags 0x0 reason: reason from the fpwalk test",
}


def parse_expect(out):
    chain, syms, end = [], {}, None
    for line in out.splitlines():
        m = re.match(r"EXPECT chain (.*)$", line)
        if m:
            chain = m.group(1).split()
        m = re.match(r"EXPECT sym (\S+) (\S+) ([0-9a-fA-F]+)$", line)
        if m:
            syms[m.group(1)] = (m.group(2), int(m.group(3), 16))
        m = re.match(r"EXPECT end (.*)$", line)
        if m:
            end = m.group(1)
    return chain, syms, end


def frames_of(lines):
    frames, bad = [], []
    for l in lines:
        if not l.startswith("frame "):
            continue
        m = FRAME.match(l)
        if m:
            frames.append((m.group(3), int(m.group(4), 16), m.group(5), int(m.group(6), 16) if m.group(6) else None))
        elif NOIMG.match(l):
            frames.append((None, 0, None, None))
        else:
            bad.append(l)
    return frames, bad


def check_chain(chain, syms, frames, fail):
    pos = 0
    for name in chain:
        want_image, want_off = syms.get(name, (None, None))
        while pos < len(frames) and frames[pos][2] != name:
            pos += 1
        if pos == len(frames):
            fail("symbol %s is not in the frames, in order" % name)
            return
        image, off, sym, symoff = frames[pos]
        if want_image and want_image != "dladdr-failed":
            if image != want_image:
                fail("%s is in image %s, dladdr says %s" % (name, image, want_image))
            elif off - symoff != want_off:
                fail("%s: offset in image 0x%x minus offset in symbol 0x%x is not dladdr's 0x%x" % (name, off, symoff, want_off))
        pos += 1


def check_block(case, block, out, fail, what=None):
    chain, syms, end = parse_expect(out)
    noimage = "EXPECT noimage" in out
    lines = block.splitlines()
    frames, bad = frames_of(lines)
    for b in bad:
        fail("a frame line has an unexpected shape: %r" % b)
    if not frames:
        fail("no frame line")
        return
    ends = [l for l in lines if l.startswith("frames end: ")]
    if len(ends) != 1:
        fail("expected one 'frames end:' line, found %d" % len(ends))
    elif end and end != "any" and end not in ends[0]:
        fail("frames end %r does not contain %r" % (ends[0], end))
    check_chain(chain, syms, frames, fail)
    if noimage and (not frames or frames[0][0] is not None):
        fail("frame 0 is expected to be 'no image'")
    if what is not None:
        wl = [l for l in lines if l.startswith("what: ")]
        if len(wl) != 1 or not wl[0][len("what: "):].startswith(what):
            fail("the what line is %r, expected it to start with %r" % (wl, what))


def check_info(case, res, off_rc, f):
    out, err = res["out"], res["err"]
    lines = [l for l in err.splitlines() if l.startswith("crash info: ")]
    words = [l for l in lines if re.search(r": word \d+: \"", l)]
    if case != "info":
        if words:
            f("crash info lines for a case with no messages: %r" % words[:2])
        return
    image = [l.split(" ", 2)[2] for l in out.splitlines() if l.startswith("EXPECT infoimage ")]
    want = [l[len("EXPECT info "):] for l in out.splitlines() if l.startswith("EXPECT info ") and not l.startswith("EXPECT infoimage")]
    nowant = [l[len("EXPECT noinfo "):] for l in out.splitlines() if l.startswith("EXPECT noinfo ")]
    if err.count(BEGIN) != 1 or err.count(END) != 1:
        f("expected exactly one crash report")
        return
    block = err[err.index(BEGIN):err.index(END)]
    got = {}
    for l in block.splitlines():
        m = re.match(r'^crash info: (.*?): word (\d+): "(.*)"$', l)
        if m:
            got[m.group(3)] = (m.group(1), int(m.group(2)))
    for text in want:
        if text not in got:
            f("message %r was not printed" % text)
        elif image and got[text][0] != image[0]:
            f("message %r is attributed to %s, not %s" % (text, got[text][0], image[0]))
    if sorted(w for _, w in got.values()) != [1, 2, 6]:
        f("printed words %r, expected exactly words 1, 2 and 6" % sorted(w for _, w in got.values()))
    for bad in nowant:
        if any(bad in l for l in lines):
            f("text %r must not be printed" % bad)
    if off_rc is not None and res["rc"].strip() != off_rc:
        f("exit status %s differs from %s with the mode off" % (res["rc"].strip(), off_rc))


def check_case(case, res, failures):
    def fail(mode):
        return lambda msg: failures.append("%s %s: %s" % (case, mode, msg))

    rc = {m: res[m]["rc"].strip() for m in res}
    if "off" in res:
        err = res["off"]["err"]
        if re.search(r"^frame \d+", err, re.M) or TBEGIN in err or BEGIN in err:
            fail("off")("a diagnostic was printed with the mode off")
    if "fpwalk" in res:
        f = fail("fpwalk")
        err = res["fpwalk"]["err"]
        if err.count(BEGIN) != 1 or err.count(END) != 1:
            f("expected exactly one crash report, got %d begin / %d end" % (err.count(BEGIN), err.count(END)))
        else:
            block = err[err.index(BEGIN):err.index(END) + len(END)]
            body = block.splitlines()[1:-1]
            keys = [l.partition(": ")[0] for l in body if not l.startswith("frame")]
            if keys != ["process", "signal", "fault", "pc", "lr"]:
                f("the v1 lines are %r" % keys)
            check_block(case, block, res["fpwalk"]["out"], f)
        if "off" in rc and rc["fpwalk"] != rc["off"]:
            f("exit status %s differs from %s with the mode off" % (rc["fpwalk"], rc["off"]))
    if "info" in res:
        check_info(case, res["info"], rc.get("off"), fail("info"))
    if "trace" in res:
        f = fail("trace")
        err = res["trace"]["err"]
        if case in TRACE_WHAT:
            if err.count(TBEGIN) < 1 or err.count(TEND) != err.count(TBEGIN):
                f("expected a abort trace block, got %d begin / %d end" % (err.count(TBEGIN), err.count(TEND)))
            else:
                blocks = [b for b in err.split(TBEGIN)[1:]]
                block = blocks[0].split(TEND)[0]
                check_block(case, block, res["trace"]["out"], f, TRACE_WHAT[case])
        elif TBEGIN in err:
            f("an abort trace block for a crash that goes through no abort path")
        if "off" in rc and rc["trace"] != rc["off"]:
            f("exit status %s differs from %s with the mode off" % (rc["trace"], rc["off"]))


def self_test():
    problems = []
    out = "EXPECT chain f_inner f_outer\nEXPECT sym f_inner /bin/p 100\nEXPECT sym f_outer /bin/p 200\n"
    good = ["frame 0 pc: /bin/p+0x108 (f_inner+0x8)", "frame 1: /bin/p+0x208 (f_outer+0x8)", "frames end: end of chain"]
    fails = []
    check_block("x", "\n".join(good), out, fails.append)
    if fails:
        problems.append("the checker rejects a good block: %r" % fails)
    doctored = {
        "wrong image": [good[0].replace("/bin/p", "/bin/q"), good[1], good[2]],
        "wrong offset": ["frame 0 pc: /bin/p+0x109 (f_inner+0x8)", good[1], good[2]],
        "wrong order": [good[1].replace("frame 1", "frame 0"), good[0].replace("frame 0 pc", "frame 1"), good[2]],
        "missing symbol": [good[0], good[2]],
        "no end line": good[:2],
        "bad shape": [good[0], "frame 1: /bin/p 0x208", good[2]],
    }
    for name, lines in doctored.items():
        fails = []
        check_block("x", "\n".join(lines), out, fails.append)
        if not fails:
            problems.append("the checker accepts a doctored block: %s" % name)
    out = "EXPECT infoimage /bin/p\nEXPECT info one message\nEXPECT info two message\nEXPECT noinfo hidden\n"

    def report(lines):
        return {"out": out, "err": BEGIN + "\n" + "\n".join(lines) + "\n" + END + "\n", "rc": "134"}
    ok = ['crash info: /bin/p: word 1: "one message"', 'crash info: /bin/p: word 2: "two message"']
    doctored = {
        "good": (ok + ['crash info: /bin/p: word 6: "x"'], False),
        "missing message": (ok[:1] + ['crash info: /bin/p: word 6: "x"'], True),
        "wrong image": ([ok[0].replace("/bin/p", "/bin/q")] + ok[1:] + ['crash info: /bin/p: word 6: "x"'], True),
        "extra word": (ok + ['crash info: /bin/p: word 6: "x"', 'crash info: /bin/p: word 7: "y"'], True),
        "hidden text": (ok + ['crash info: /bin/p: word 6: "hidden stuff"'], True),
    }
    for name, (lines, bad) in doctored.items():
        fails = []
        check_info("info", report(lines), None, fails.append)
        if bool(fails) != bad:
            problems.append("check_info %s: failures %r" % (name, fails))
    for p in problems:
        print("SELF-TEST FAIL", p)
    return not problems


def main():
    if not self_test():
        sys.exit(1)
    if "--self-test" in sys.argv or len(sys.argv) < 2:
        print("self-test ok")
        return
    d = sys.argv[1]
    failures = []
    for case in CASES:
        res = {}
        for mode in ("off", "fpwalk", "trace", "info"):
            try:
                res[mode] = {e: open(os.path.join(d, "%s.%s.%s" % (case, mode, e)), "rb").read().decode("utf-8", "replace")
                             for e in ("out", "err", "rc")}
            except FileNotFoundError:
                pass
        if not res:
            failures.append("%s: the guest produced no output" % case)
            continue
        n = len(failures)
        check_case(case, res, failures)
        print("%-9s %s" % (case, "FAIL" if len(failures) > n else "ok"))
    for f in failures:
        print("FAIL", f)
    print("crash-report-fpwalk: %s" % ("FAILED" if failures else "all cases ok"))
    sys.exit(1 if failures else 0)


if __name__ == "__main__":
    main()
