"""Summarize paired runs after run.sh verifies every frame."""
import sys
from collections import defaultdict
from pathlib import Path
from statistics import median

root = Path(sys.argv[1])
data = defaultdict(lambda: defaultdict(list))
for row in (root / 'runs').read_text().splitlines():
    index, variant, mode = row.split()
    metrics = data[variant]
    record = {}
    for line in (root / (index + '.err')).read_text().splitlines():
        fields = line.split()
        if fields[:1] == ['cpu_ns'] and mode == 'plain':
            metrics['cpu'].append(int(fields[1]))
        elif fields[:1] == ['audio_ns']:
            record[fields[1]] = int(fields[2])
    if mode != 'plain':
        assert {'0': 'spu', '1': 'channels', '2': 'decode'}[mode] in record
        if mode == '0':
            record['audio'] = sum(record[k] for k in ('spu', 'transfer', 'read'))
        for key, value in record.items():
            metrics[key].append(value)
for variant, metrics in data.items():
    cpu = median(metrics['cpu'])
    print(variant)
    for key, values in metrics.items():
        print(f'{key:10} {median(values)/1e6:9.3f} ms {100*median(values)/cpu:7.4f}% '
              f'[{min(values)/1e6:.3f}, {max(values)/1e6:.3f}] n={len(values)}')
