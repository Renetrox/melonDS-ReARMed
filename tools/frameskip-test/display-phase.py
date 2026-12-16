"""Run the synthetic alternating-screen ROM against an existing software core.

From repository root: python3 tools/frameskip-test/display-phase.py CORE.so
No commercial ROM or BIOS is required. Test only requested drawing and exact
state/audio/image outputs; it is not a performance benchmark.
"""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

core = Path(sys.argv[1]).resolve()
length = 120
with tempfile.TemporaryDirectory() as directory:
    directory = Path(directory)
    runner = directory / "runner"
    subprocess.run(["gcc", "-O2", "-rdynamic", f"-DFRAMES={length}",
                    "-DMELONDS_TEST_EPOCH=1700000000",
                    "-Isrc/libretro/libretro-common/include",
                    "tools/frameskip-test/smoke.c", "-ldl", "-o", runner],
                   check=True)

    def run(mode, limit, threaded, capture):
        # Avoid external benchmark state or overrides from a developer shell.
        env = {k: v for k, v in os.environ.items() if not k.startswith("MELONDS_")}
        env.update(TZ="UTC", MELONDS_TEST_PHASE_SWAP="1",
                   MELONDS_TEST_LIMIT=str(limit))
        with tempfile.TemporaryDirectory(dir=directory) as system:
            result = subprocess.run([runner, core, system, mode, str(threaded),
                                     "0", str(capture), "1", "1", "0"],
                                    env=env, text=True, capture_output=True)
        if result.returncode:
            raise RuntimeError(result.stderr + result.stdout)
        rows = [line.split()[2:] for line in result.stdout.splitlines()
                if line.startswith("frame ")]
        assert len(rows) == length and all(len(row) == 6 for row in rows)
        periods = re.findall(r"display_period=(\d+)", result.stderr)
        assert periods and periods[-1] == "2", (mode, threaded, capture, periods)
        return rows

    for threaded in (0, 1):
        for capture in (0, 1):
            reference = run("disabled", 1, threaded, capture)
            # The special cartridge alternates screen routing; its observable
            # output should actually change in the stable part of the trace.
            assert all(reference[i][-1] != reference[i-1][-1]
                       for i in range(24, length)), ("fixture", threaded, capture)
            for limit in range(1, 6):
                actual = run("fixed", limit, threaded, capture)
                drawn = []
                for i, (a, b) in enumerate(zip(actual, reference)):
                    assert a[:-1] == b[:-1], (threaded, capture, limit, i, "guest/audio")
                    if i == 0 or a[-1] != actual[i-1][-1]:
                        assert a[-1] == b[-1], (threaded, capture, limit, i, "video")
                        if i >= 24: drawn.append(i)
                # Unlike the old odd-limit phase lock, both phases are displayed.
                assert {i % 2 for i in drawn} == {0, 1}, (threaded, capture, limit, drawn)
                assert abs(len(drawn) - (length - 24) / (limit + 1)) <= 4, (
                    threaded, capture, limit, "cadence", len(drawn))
                print("PASS", threaded, capture, limit, len(drawn), flush=True)
