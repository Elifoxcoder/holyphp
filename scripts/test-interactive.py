#!/usr/bin/env python3
"""
Real-PTY interactive I/O and CLI regression suite for HolyPHP on Linux.

Verifies that prompts printed before input()/readline()/fgets()/fgetc() reach the
terminal BEFORE waiting for stdin across:
  - compiled native executables (hphp build -o)
  - hphp run / hphp <file> / hphp dev
  - color input(..., GREEN), empty line, >4KB line, EOF
  - docs/libraries/examples/cli/02-interactive-setup.hphp
  - fgets(fopen("/dev/stdin", "rb")) and fgetc(stdin)
  - hphp create interactive wizard + running/testing generated project
  - non-zero exit codes & CLI argument forwarding
"""
import argparse
import os
import pty
import select
import subprocess
import sys
import tempfile
import time


def pty_step_test(cmd, steps, label, cwd=None, timeout_per_step=8.0):
    master, slave = pty.openpty()
    p = subprocess.Popen(
        cmd,
        stdin=slave,
        stdout=slave,
        stderr=slave,
        cwd=cwd,
        close_fds=True,
    )
    os.close(slave)
    buf = b""
    pos = 0
    try:
        for i, (wait_for, send_line) in enumerate(steps):
            deadline = time.time() + timeout_per_step
            found = -1
            while time.time() < deadline:
                found = buf.find(wait_for, pos)
                if found >= 0:
                    break
                r, _, _ = select.select([master], [], [], 0.05)
                if r:
                    try:
                        chunk = os.read(master, 8192)
                        if chunk:
                            buf += chunk
                            continue
                    except OSError:
                        pass
                if p.poll() is not None:
                    # Drain any remaining bytes after exit
                    for _ in range(5):
                        r2, _, _ = select.select([master], [], [], 0.03)
                        if not r2:
                            break
                        try:
                            c2 = os.read(master, 8192)
                            if not c2:
                                break
                            buf += c2
                        except OSError:
                            break
                    found = buf.find(wait_for, pos)
                    break
            assert found >= 0, (
                f"[{label}] step {i}: expected {wait_for!r} BEFORE sending {send_line!r}; "
                f"unscanned={buf[pos:]!r} all={buf!r} rc={p.poll()}"
            )
            pos = found + len(wait_for)
            if send_line is not None:
                os.write(master, send_line)

        deadline = time.time() + timeout_per_step
        while time.time() < deadline:
            r, _, _ = select.select([master], [], [], 0.05)
            if r:
                try:
                    chunk = os.read(master, 8192)
                    if chunk:
                        buf += chunk
                        continue
                except OSError:
                    break
            if p.poll() is not None:
                break
        rc = p.wait(timeout=3)
        return rc, buf[pos:], buf
    finally:
        if p.poll() is None:
            p.kill()
            p.wait()
        os.close(master)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--hphp", default="./hphp", help="Path to hphp binary")
    args = ap.parse_args()

    hphp = os.path.abspath(args.hphp)
    repo = os.path.abspath(os.path.join(os.path.dirname(__file__), ".."))
    setup_ex = os.path.join(repo, "docs/libraries/examples/cli/02-interactive-setup.hphp")

    with tempfile.TemporaryDirectory(prefix="hphp_pty_") as td:
        # 1. Multi-prompt echo/print + input/readline across compiled, run, shorthand, dev
        prog = os.path.join(td, "multi.hphp")
        exe = os.path.join(td, "multi_bin")
        with open(prog, "w") as f:
            f.write(
                '<?php\n'
                'echo "STEP1";\n'
                '$a = input("Enter A: ");\n'
                'echo "GOT_A=" . $a;\n'
                'print("Enter B: ");\n'
                '$b = readline("");\n'
                'echo "GOT_B=" . $b;\n'
                '$c = input("Color C: ", GREEN);\n'
                'echo "GOT_C=" . $c;\n'
                'print("Enter D: ");\n'
                '$d = input();\n'
                'echo "GOT_D=" . $d;\n'
                'print("Enter E: ");\n'
                '$e = readline();\n'
                'echo "GOT_E=" . $e;\n'
            )
        subprocess.run([hphp, "build", prog, "-o", exe], check=True)
        for label, cmd in [
            ("compiled", [exe]),
            ("hphp run", [hphp, "run", prog]),
            ("hphp shorthand", [hphp, prog]),
            ("hphp dev", [hphp, "dev", prog]),
        ]:
            rc, tail, full = pty_step_test(
                cmd,
                [
                    (b"STEP1", None),
                    (b"Enter A: ", b"Alice\n"),
                    (b"GOT_A=Alice", None),
                    (b"Enter B: ", b"Bob\n"),
                    (b"GOT_B=Bob", None),
                    (b"Color C: ", b"\n"),
                    (b"GOT_C=", None),
                    (b"Enter D: ", b"ZeroIn\n"),
                    (b"GOT_D=ZeroIn", None),
                    (b"Enter E: ", b"ZeroRL\n"),
                ],
                label,
            )
            assert rc == 0 and b"GOT_E=ZeroRL" in tail, f"{label}: rc={rc} tail={tail!r} full={full!r}"
            print(f"PASS {label}")

        # 2. Long (>5KB) line & EOF handling in input() via hphp run (piped)
        long_str = "x" * 5200
        long_prog = os.path.join(td, "long.hphp")
        with open(long_prog, "w") as f:
            f.write('<?php\nprint("LONG: ");\n$s = input();\necho "LEN=" . strlen($s);\n$r = readline();\necho "RL=" . $r;\n$e = input("EOF: ");\necho "END=" . strlen($e);\n')
        res = subprocess.run([hphp, "run", long_prog], input=long_str + "\nok_rl\n", text=True, capture_output=True, check=True)
        assert res.stdout.startswith("LONG: "), f"prompt order wrong: {res.stdout[:80]!r}"
        assert "LEN=5200" in res.stdout and "RL=ok_rl" in res.stdout and "END=0" in res.stdout, f"long/EOF failed: {res.stdout!r}"
        print("PASS long_line_zero_arg_and_eof")

        # 3. 02-interactive-setup.hphp in real PTY
        rc, tail, full = pty_step_test(
            [hphp, "run", setup_ex],
            [
                (b"Project name [my_app]: ", b"cool_app\n"),
                (b"Choose 1-3 [1]: ", b"2\n"),
                (b"Add tests? (Y/n) ", b"y\n"),
                (b"Create it? (Y/n) ", b"y\n"),
            ],
            "02-interactive-setup",
        )
        assert rc == 0 and b"created cool_app" in tail, f"setup failed: rc={rc} tail={tail!r}"
        print("PASS 02-interactive-setup")

        # 4. fopen("/dev/stdin", "rb") + fgets + fgetc interactive loop in PTY
        fg = os.path.join(td, "fstdin.hphp")
        with open(fg, "w") as f:
            f.write(
                '<?php\n'
                '$fh = fopen("/dev/stdin", "rb");\n'
                'print("Q1: ");\n'
                '$l1 = fgets($fh);\n'
                'echo "R1=" . strval($l1);\n'
                'print("Q2: ");\n'
                '$l2 = fgets($fh);\n'
                'echo "R2=" . strval($l2);\n'
                'fclose($fh);\n'
                'print("CH: ");\n'
                '$ch = fgetc();\n'
                'echo "GOT_CH=" . strval($ch);\n'
            )
        rc, tail, _ = pty_step_test(
            [hphp, "run", fg],
            [
                (b"Q1: ", b"hello\n"),
                (b"R1=hello", None),
                (b"Q2: ", b"world\n"),
                (b"R2=world", None),
                (b"CH: ", b"Z\n"),
            ],
            "fgets_fgetc_stdin",
        )
        assert rc == 0 and b"GOT_CH=Z" in tail, f"fgets/fgetc failed: rc={rc} tail={tail!r}"
        print("PASS fgets_fgetc_stdin")

        # 5. hphp create interactive wizard in PTY + hphp test + interactive hphp run inside project
        rc, tail, full = pty_step_test(
            [hphp, "create", "demo_proj"],
            [
                (b"Choose 1-4 [1]: ", b"1\n"),
                (b"Description [A HolyPHP program.]: ", b"\n"),
                (b"Author", b"\n"),
                (b"License [MIT]: ", b"\n"),
                (b"(y/N): ", b"n\n"),
                (b"(Y/n): ", b"n\n"),
            ],
            "hphp_create_pty",
            cwd=td,
            timeout_per_step=12.0,
        )
        assert rc == 0 and b"done. next steps:" in tail, f"hphp create failed: rc={rc} tail={tail!r} full={full!r}"
        proj_dir = os.path.join(td, "demo_proj")
        t_res = subprocess.run([hphp, "test"], cwd=proj_dir, capture_output=True, text=True)
        assert t_res.returncode == 0, f"created proj hphp test failed: {t_res.stdout} {t_res.stderr}"
        rc, tail, _ = pty_step_test(
            [hphp, "run"],
            [(b"What is your name? ", b"Elifox\n")],
            "created_proj_run",
            cwd=proj_dir,
        )
        assert rc == 0 and b"Hello, Elifox!" in tail, f"created proj run failed: rc={rc} tail={tail!r}"
        print("PASS hphp_create_pty_and_run_test")

        # 6. Exit code propagation & CLI arg forwarding
        arg_prog = os.path.join(td, "args.hphp")
        with open(arg_prog, "w") as f:
            f.write('<?php\necho "C=" . count($argv) . " A1=" . $argv[1] . " A2=" . $argv[2];\nexit(42);\n')
        res = subprocess.run([hphp, "run", arg_prog, "--", "foo", "bar baz"], capture_output=True, text=True)
        assert res.returncode == 42 and "C=3 A1=foo A2=bar baz" in res.stdout, (
            f"exit/args failed: rc={res.returncode} out={res.stdout!r} err={res.stderr!r}"
        )
        print("PASS exit_code_and_argv")

    print("\nALL INTERACTIVE PTY & CLI TESTS PASSED!")


if __name__ == "__main__":
    main()
