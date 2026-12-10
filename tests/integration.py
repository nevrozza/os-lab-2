"""Run parent/child as real processes; no mocking or external dependencies."""
import pathlib
import subprocess
import sys
import tempfile

parent = pathlib.Path(sys.argv[1]).resolve()
error = b"ERROR: expected an uppercase first letter"

def run(data, directory, executable=parent):
    return subprocess.run([str(executable)], input=data, cwd=directory,
                          capture_output=True, timeout=10)

with tempfile.TemporaryDirectory() as tmp:
    directory = pathlib.Path(tmp)
    filename = "result with spaces.txt"
    valid = ["Hello", "World", "A" + "x" * 1000000]
    invalid = ["hello", "world", "", "a" * 1000000]
    lines = ["Hello", "hello", "World", "world", "", valid[-1], invalid[-1]]
    (directory / filename).write_bytes(b"old contents\n")
    newline = "\r\n" if sys.platform == "win32" else "\n"
    result = run(newline.join([filename, *lines]).encode("ascii"), directory)
    assert result.returncode == 0, result.stderr
    assert result.stdout.splitlines() == [error] * len(invalid), result.stdout
    assert (directory / filename).read_bytes() == ("\n".join(valid) + "\n").encode("ascii")
    assert b"parent PID=" in result.stderr and b"child PID=" in result.stderr

    result = run(b"missing-folder/output.txt\nHello\n", directory)
    assert result.returncode != 0 and result.stderr

    if sys.platform.startswith("linux"):
        import resource

        def limit_memory():
            limit = 32 * 1024 * 1024
            resource.setrlimit(resource.RLIMIT_AS, (limit, limit))

        huge_line = b"A" + b"x" * (40 * 1024 * 1024) + b"\n"
        result = subprocess.run([str(parent)], input=b"oom.txt\n" + huge_line,
                                cwd=directory, capture_output=True, timeout=15,
                                preexec_fn=limit_memory)
        assert result.returncode == 1, (result.returncode, result.stderr)
        assert b"Out of memory." in result.stderr, result.stderr

print("Integration checks passed.")
