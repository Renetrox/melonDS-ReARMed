"""Compare two cores from power-on. Run from melonDS with ROM directory and two core paths."""
import os
from pathlib import Path
import subprocess
import sys
import tempfile

roms, *cores = map(Path, sys.argv[1:])
assert len(cores) == 2
for game, length in [('kart', 3000), ('lego', 3000)]:
    with tempfile.TemporaryDirectory() as root:
        runner = Path(root) / 'bench'
        subprocess.run(['gcc', '-O2', '-rdynamic', '-DAUDIO_BENCH', '-DWALL_BENCH',
                        '-DMELONDS_TEST_EPOCH=1700000000', f'-DFRAMES={length}',
                        '-Isrc/libretro/libretro-common/include', 'tools/frameskip-test/smoke.c',
                        '-ldl', '-o', runner], check=True)
        env = dict(os.environ, TZ='UTC', MELONDS_TEST_FAST_MEMORY='1',
                   MELONDS_TEST_CACHE='1', MELONDS_TEST_CYCLES='1', MELONDS_TEST_LIMIT='1',
                   MELONDS_WORKERS='2', MELONDS_COLD_BOOT='1',
                   MELONDS_TEST_ROM=str((roms / (game + '.nds')).resolve()))
        env.pop('MELONDS_KART_INPUT', None)
        if game == 'kart':
            env['MELONDS_KART_INPUT'] = '1'
        reference = None
        for core in cores:
            with tempfile.TemporaryDirectory() as system:
                result = subprocess.run([runner, core.resolve(), system, 'fixed', '1', '0',
                                         '0', '1', '1', '1'], env=env, check=True,
                                        stdout=subprocess.PIPE, text=True)
            frames = [s.split()[4:] for s in result.stdout.splitlines() if s.startswith('cycle 0 frame ')]
            assert len(frames) == length and all(len(row) == 3 for row in frames)
            if reference is None:
                reference = frames
            for i, (actual, expected) in enumerate(zip(frames, reference)):
                assert actual[:2] == expected[:2], (game, i, 'PCM')
                assert actual[2] == expected[2], (game, i, 'video')
        print(game, length, 'frames matched')
