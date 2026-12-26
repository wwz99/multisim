"""
Where the time of a delivery goes: waiting, checks with their parts, review sessions and repeated rounds.

deliver.py books the stages, prints the table and stores it in the receipt. Nothing here decides a check.
"""
import json
from pathlib import Path
from time import monotonic


def load(path):
    try:
        return json.loads(Path(path).read_text(encoding='utf-8'))
    except (OSError, ValueError):
        return {}


def parts_of(check, report):
    """Returns {part: seconds} of one finished check from the report that it wrote."""
    data = load(report) if report else {}
    parts, folder = {}, Path(report).parent if report else None
    build = data.get('build') or {}
    for stage, row in ((build.get('ninja') or {}).get('stages') or {}).items():
        if row['steps']:
            parts[{'compile': '编译', 'link': '链接'}[stage]] = row['seconds']
    for row in data.get('commands') or []:
        if row.get('seconds') is not None and 'file' not in row and row.get('name') != 'architecture':
            parts[row['name']] = parts.get(row['name'], 0) + row['seconds']
    # The parts of a file that runs in several processes side by side count with the longest one.
    for row in data.get('commands') or []:
        if row.get('seconds') is not None and 'file' in row:
            parts[row['file']] = max(parts.get(row['file'], 0), row['seconds'])
    for row in data.get('results') or []:
        if row.get('seconds') is not None:
            parts[row['id']] = row['seconds']
    for path in (folder / 'architecture/times.json', folder / 'times.json') if folder else ():
        parts.update({f'架构 {name}': seconds for name, seconds in load(path).items()})
    return {name: round(seconds, 1) for name, seconds in parts.items()}


class Times:
    """The clock of one submit command."""

    def __init__(self):
        self.start, self.rounds, self.stages = monotonic(), 0, []

    def book(self, stage, seconds, **details):
        self.stages.append({'stage': stage, 'seconds': round(seconds, 1), 'round': self.rounds, **details})

    def total(self):
        return round(monotonic() - self.start, 1)

    def summary(self):
        """Returns what the receipt keeps."""
        return {'total_seconds': self.total(), 'rounds': self.rounds, 'stages': self.stages}

    def render(self):
        """Shows the stages in order, with the slow parts of each check below it."""
        lines = [f'耗时：共 {clock(self.total())}，第 {self.rounds} 轮完成']
        for row in self.stages:
            note = '，沿用已有结果' if row.get('reused') else ''
            lines.append(f"  {clock(row['seconds']):>8}  {row['stage']}（第 {row['round']} 轮{note}）")
            slow = sorted((row.get('parts') or {}).items(), key=lambda part: -part[1])
            lines += [f'            {clock(seconds):>8}  {name}' for name, seconds in slow[:12] if seconds >= 1]
        return '\n'.join(lines)


def clock(seconds):
    return f'{int(seconds) // 60}:{int(seconds) % 60:02d}'
