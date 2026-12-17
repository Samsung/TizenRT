#!/usr/bin/env python3
"""Run ostest through the QEMU serial console and record its result."""
import sys
from pathlib import Path

import pexpect


class UartLog:
    def __init__(self, artifact):
        self.artifact = artifact

    def write(self, data):
        self.artifact.write(data)
        # CR and NUL are guest console controls; strip them for readable live CI logs.
        sys.stdout.buffer.write(data.translate(None, b"\r\x00"))

    def flush(self):
        self.artifact.flush()
        sys.stdout.buffer.flush()


def run(qemu, kernel, log):
    args = ["-M", "lm3s6965evb", "-kernel", kernel, "-nographic",
            "-monitor", "none", "-net", "none"]
    with pexpect.spawn(qemu, args, echo=False, logfile=None) as guest:
        guest.logfile_read = log
        stage = "TASH prompt"
        try:
            guest.expect_exact(b"TASH>>", timeout=60)
            guest.send(b"ostest\r")
            stage = "user_main completion"
            fatal = rb"up_assert: Assertion failed|qemu: fatal:"
            if guest.expect([b"user_main: Exiting", fatal], timeout=1800) == 1:
                guest.expect([pexpect.EOF, pexpect.TIMEOUT], timeout=5)
                return False, "Guest assertion or QEMU fatal error during ostest"
            stage = "ostest_main exit status"
            # TESTING_OSTEST_WAITRESULT is on in this config, so ostest_main
            # waits for the test task and prints the final result status.
            status_line = rb"ostest_main: Exiting with status (\d+)\r*\n"
            if guest.expect([status_line, fatal], timeout=600) == 1:
                guest.expect([pexpect.EOF, pexpect.TIMEOUT], timeout=5)
                return False, "Guest assertion or QEMU fatal error during ostest"
            if int(guest.match.group(1)) != 0:
                return False, "ostest_main exited with status " + guest.match.group(1).decode()
        except pexpect.EOF:
            return False, "QEMU exited before " + stage
        except pexpect.TIMEOUT:
            return False, "Timed out waiting for " + stage
    return True, "ostest completed with status 0"


def scan_errors(log_path):
    body = Path(log_path).read_text(errors="replace")
    patterns = ("ERROR", "Assertion failed", "qemu: fatal", "Thread order unexpected")
    return [line.rstrip("\r") for line in body.splitlines()
            if any(pattern in line for pattern in patterns)]


def main(qemu, kernel, output):
    directory = Path(output)
    directory.mkdir(parents=True, exist_ok=True)
    log_path = directory / "ostest-uart.log"
    with log_path.open("wb") as log:
        success, result = run(qemu, kernel, UartLog(log))
    failures = scan_errors(log_path)
    if success and failures:
        success = False
        result = "ostest completed but logged " + str(len(failures)) + " error lines"
    diag_path = directory / "ostest-diag.txt"
    with diag_path.open("w") as diag:
        diag.write(result + "\n")
        for line in failures[:20]:
            diag.write("    " + line + "\n")
    print(result)
    for line in failures[:20]:
        print("    " + line)
    (directory / "ostest.txt").write_text(result + "\n")
    return 0 if success else 1


if __name__ == "__main__":
    sys.exit(main(*sys.argv[1:]))
