"""Replay equal windows from AUDIO_BENCH states. Arguments: runner, directory, one or more cores."""
import os
from pathlib import Path
import re
import subprocess
import sys
import tempfile

runner, root, *cores = map(Path, sys.argv[1:])
assert cores
for game in ('lego', 'kart', 'giana'):
    reference = None
    for workers in (1, 2, 4):
        for mode in ('disabled', 'fixed', 'adaptive'):
            for core in cores:
                env = dict(os.environ, TZ='UTC', MELONDS_TEST_FAST_MEMORY='1',
                           MELONDS_TEST_CACHE='1', MELONDS_TEST_CYCLES='1',
                           MELONDS_TEST_LIMIT='2', MELONDS_WORKERS=str(workers),
                           MELONDS_TEST_ROM=str(root / (game + '.nds')),
                           AUDIO_STATE=str(root / (game + '.state')))
                with tempfile.TemporaryDirectory() as system:
                    run = subprocess.run([runner.resolve(), core.resolve(), system, mode,
                                          '1', '0', '0', '1', '1', '1'], env=env,
                                         capture_output=True, text=True, check=True)
                frames = [line.split()[4:] for line in run.stdout.splitlines()
                          if line.startswith('cycle 0 frame ')]
                assert frames and all(len(f) == 3 for f in frames)
                if reference is None:
                    reference = frames
                assert len(frames) == len(reference)
                for i, (frame, expected) in enumerate(zip(frames, reference)):
                    assert frame[:2] == expected[:2], (game, workers, mode, i, 'PCM')
                    # A skipped presentation repeats the previous host image.
                    if mode == 'disabled' or not i or frame[2] != frames[i-1][2]:
                        assert frame[2] == expected[2], (game, workers, mode, i, 'video')
                elapsed = int(re.search(r'wall_ns (\d+)', run.stderr)[1])
                print(core.parent.name, game, workers, mode, len(frames), round(len(frames)*1e9/elapsed, 2),
                      flush=True)
