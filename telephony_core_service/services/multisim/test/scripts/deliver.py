#!/usr/bin/env python3
"""
Daily delivery of one task: claim it, hand it over with every commit, let an independent AI session review it and push
main.

  next                          cards that can be claimed now, active claims and a batch that can run in parallel
  claim TASK --stage T1         reserve a card on the remote; renew, release and status work on the same claim
  note TASK --stages T3,T4      start the handoff note of the next delivery
  check TASK                    fast rules on the committed candidate: scope, design, note, ledger, ownership
  submit TASK                   merge main, run the gates, get the independent review, push, report what changed
  audit                         verify that every delivered commit on main is covered by a review receipt

Every command runs the scripts of the current origin/main, never the copy under review. The candidate, an environment
variable or an option cannot choose another base. The checks run on the machine of the developer: they stop mistakes,
not a person who pushes by hand; audit shows such pushes afterwards.

Exit codes: 0 done, 1 a rule or a check failed or the review was returned, 2 a decision of the architecture owner is
needed, 3 environment or remote problem, 75 still running: repeat the same command.
"""
import argparse
import contextlib
import datetime
import fcntl
import json
import os
import pwd
import re
import shutil
import signal
import subprocess
import sys
import time
import uuid
from pathlib import Path

import behavior_evidence as evidence
import check_document_references as documents
import delivery_rules as rules
import delivery_times as times
import gate_inputs as inputs
import task_board as board
from _paths import CORE, REPO, TEST

sys.path.insert(0, str(TEST / 'cases/architecture'))
import check_structure  # noqa: E402  (needs the path above)

SCRIPTS = 'telephony_core_service/services/multisim/test/scripts/'
GUIDE = 'telephony_core_service/docs/SIM_Architecture_Decision_and_AI_Authority_Guide.md'
SESSIONS = Path.home() / '.claude/projects'
CLAIMS = 'refs/multisim/claims/'
SEEN = 'refs/multisim/remote-claims/'
DEPENDENCIES = Path.home() / '.cache/multisim/deps'
FAILED, NEEDS_OWNER, ENVIRONMENT, RUNNING = 1, 2, 3, 75
HEAVY = ('target', 'legacy', 'both')
# The self-tests that read the live ledger and documents: a change of these can break them without any code.
DOCUMENT_TESTS = ('test_task_board', 'test_navigation', 'test_ai_delegation', 'test_delivery_rules')
REVIEW_SECONDS = 3 * 3600


# A repository may hold local replacements for commits; what is compared and reviewed is what the remote receives.
os.environ['GIT_NO_REPLACE_OBJECTS'] = '1'


class Stop(Exception):
    """Ends a command with an exit code and an explanation for the developer."""
    def __init__(self, code, text):
        super().__init__(text)
        self.code = code


def run(command, cwd, **options):
    """Runs a command and returns its text; bytes of archives and other binary content survive the round trip."""
    return subprocess.run([str(part) for part in command], cwd=cwd, capture_output=True, encoding='utf-8',
                          errors='surrogateescape', **options)


def git(repo, *args, check=True, stdin=None):
    done = run(['git', '-c', 'core.quotepath=off', '-C', repo, *args], repo, input=stdin)
    if check and done.returncode:
        raise Stop(ENVIRONMENT, f"git {' '.join(map(str, args[:3]))} 失败：{done.stderr.strip()[-600:]}")
    return done.stdout.strip() if check else done


def say(text):
    print(text, flush=True)


def report_of(check, text):
    """Finds the report that test.py names in its output, for variants the inner one that states what was detected."""
    named = re.findall(r'^Report: (\S+)$', text, re.M)
    path = Path(named[-1]) if named else None
    path = path.parent / 'behavior-mutate/result.json' if path and check == 'mutation' else path
    return path if path and path.is_file() else None


def intact(row):
    """Returns whether the log and the report of a stored result still have the recorded content."""
    try:
        return (rules.digest(Path(row['log']).read_text(errors='replace')) == row['log_sha256']
                and ('report' not in row or rules.digest(Path(row['report']).read_bytes()) == row['report_sha256']))
    except OSError:
        return False


def repository(url):
    """Names a repository independently of the protocol and the account in its address."""
    return re.sub(r'^(?:\w+://)?(?:[^@/]+@)?([^/:]+):(?!\d+/)', r'\1/', re.sub(r'^\w+://(?:[^@/]+@)?', '', url)).removesuffix('/').removesuffix('.git')


def now():
    return datetime.datetime.now(datetime.timezone.utc)


def build_jobs(cpus, memory):
    """
    Limits the side by side steps of one build by processors and by memory in bytes.

    The largest compiler step takes 1.5 GB, a link 0.7 GB, most steps far less. Six at once left 3 GB of 7.7 GB free.
    """
    return max(1, min(cpus, 8, int(memory / (1.2 * 2 ** 30))))


class Delivery:
    """One checkout of a developer, its remote and the working copies used for checks and reviews."""

    def __init__(self, repo, home=None):
        self.repo = Path(git(Path(repo).resolve(), 'rev-parse', '--show-toplevel'))
        root = Path(os.environ.get('XDG_CACHE_HOME') or Path.home() / '.cache') / 'multisim/delivery'
        self.home = Path(home) if home else root / rules.digest(str(self.repo))[:12]
        self.home.mkdir(parents=True, exist_ok=True)
        self.machine_lock = root / 'build.lock' if not home else self.home / 'build.lock'
        # Results that depend on nothing but their inputs serve every checkout of this machine.
        self.results = (root if not home else self.home) / 'results'
        self.times = times.Times()
        self.jobs = str(build_jobs(os.cpu_count() or 1, os.sysconf('SC_PAGE_SIZE') * os.sysconf('SC_PHYS_PAGES')))

    # ------------------------------------------------------------------------------------------ remote state

    def fetch(self):
        """Reads main and all claims from the remote and returns the current main."""
        source, target = (git(self.repo, 'remote', 'get-url', '--all', *kind, 'origin').splitlines() for kind in ((), ('--push',)))
        if len({repository(url) for url in source + target}) != 1:
            raise Stop(ENVIRONMENT, f"origin 的读取地址 {'、'.join(source)} 和推送地址 {'、'.join(target)} 不是同一个仓库，不能作为基线")
        with self.turn('fetch'):
            git(self.repo, 'fetch', '-q', '--prune', 'origin', '+refs/heads/main:refs/remotes/origin/main',
                f'+{CLAIMS}*:{SEEN}*')
        return git(self.repo, 'rev-parse', 'refs/remotes/origin/main')

    def show(self, commit, path):
        done = git(self.repo, 'show', f'{commit}:{path}', check=False)
        return done.stdout if done.returncode == 0 else None

    def claims(self):
        """Returns {task: (claim, tip)} as last fetched."""
        found = {}
        for line in git(self.repo, 'for-each-ref', '--format=%(refname) %(objectname)', SEEN).splitlines():
            name, tip = line.split()
            text = self.show(tip, 'claim.json')
            found[name.removeprefix(SEEN)] = (json.loads(text), tip) if text else ({}, tip)
        return found

    def ledger(self, commit, assume=None):
        """Returns the ledger of a commit with its accepted deliveries; assume names a note that counts as accepted too."""
        text = self.show(commit, rules.LEDGER)
        if text is None:
            raise Stop(ENVIRONMENT, f'{commit[:12]} 中没有任务台账')
        rows = {}
        names = git(self.repo, 'ls-tree', '-r', '--name-only', commit, '--', rules.NOTES).splitlines()
        for name in sorted(names):
            found = rules.RECORD.fullmatch(name)
            if found and found['number'] and not found['receipt']:
                receipt = json.loads(self.show(commit, name[:-5] + '.review.json') or 'null')
                if name == assume:
                    receipt = {'task': found['task'], 'verdict': 'ACCEPT', 'candidate': commit}
                rows.setdefault(found['task'], []).append((json.loads(self.show(commit, name)), receipt))
        data = rules.with_deliveries(json.loads(text), rows)
        data['_source'] = {'repo': self.repo, 'head': commit, 'tree': CORE}
        return data

    @contextlib.contextmanager
    def turn(self, name):
        """Gives the working copies of one purpose to one command of this checkout at a time."""
        with (self.home / f'{name}.lock').open('a') as lock:
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                say('等待本检出中同类的另一条命令结束')
                fcntl.flock(lock, fcntl.LOCK_EX)
            yield

    @staticmethod
    def unmoved(place, commit):
        """Returns whether a working copy still shows exactly the commit that was put there."""
        return (git(place, 'rev-parse', 'HEAD') == commit
                and not git(place, 'status', '--porcelain', '--untracked-files=no'))

    def clone(self, name, commit, base):
        """Keeps one clean working copy per purpose at a fixed path so that builds stay incremental."""
        place = self.home / name
        if not (place / '.git').is_dir():
            shutil.rmtree(place, ignore_errors=True)
            place.parent.mkdir(parents=True, exist_ok=True)
            done = run(['git', 'clone', '-q', '--no-checkout', self.repo, place], self.home)
            if done.returncode:
                raise Stop(ENVIRONMENT, f'无法建立隔离检出：{done.stderr.strip()}')
        git(place, 'fetch', '-q', self.repo, commit, base)
        git(place, 'checkout', '-q', '--force', '--detach', commit)
        git(place, 'clean', '-q', '-ffdx')
        git(place, 'update-ref', 'refs/remotes/origin/main', base)
        # A working copy for checks and reviews can never push.
        git(place, 'config', 'remote.origin.pushurl', 'disabled://independent-review-does-not-push')
        return place

    # ------------------------------------------------------------------------------------------------ claims

    def local_claim(self, key):
        path = self.home / 'claims' / f'{key}.json'
        return json.loads(path.read_text(encoding='utf-8')) if path.is_file() else None

    def commit_files(self, files, message, parent):
        """Writes a commit that contains only the given files and returns its number."""
        entries = ''
        for name, text in sorted(files.items()):
            blob = git(self.repo, 'hash-object', '-w', '--stdin', stdin=text)
            entries += f'100644 blob {blob}\t{name}\n'
        tree = git(self.repo, 'mktree', stdin=entries)
        return git(self.repo, 'commit-tree', tree, *(['-p', parent] if parent else []), '-m', message)

    def publish_claim(self, key, claim, base, action):
        """Reviews one claim change lightly and publishes it. The remote accepts only one of two racing changes."""
        old, tip = self.claims().get(key, (None, None))
        found = rules.claim_problems(old, claim, now())
        if found:
            raise Stop(FAILED, rules.render(found))
        candidate = self.commit_files({'claim.json': dump(claim)}, f'{action} {key} {claim["stage"]}', tip)
        binding = {'task': key, 'stages': [claim['stage']], 'base': base, 'candidate': candidate}
        facts = [f'这是领取状态变更，不含业务代码。候选提交只有 claim.json，用 git show {candidate}:claim.json 查看，'
                 + (f'前一状态用 git show {tip}:claim.json 查看。' if tip else '此前没有领取记录。'),
                 '当前检出为 B。returned 是此前的退回记录，须与前一状态相同。核对字段、状态转换、有效期不超过 72 小时、阶段是否可以开始（task_board.py --task '
                 f'{key} --brief 或 --focus deps）、预计文件是否等于任务允许范围，以及是否覆盖他人未到期的领取。',
                 '其他有效领取：' + ('；'.join(f"{name} 到 {row['expires_at']}" for name, (row, _) in
                                    self.claims().items() if name != key and rules.active(row, now())) or '无')]
        with self.turn('claim'):
            receipt = self.review(binding, 'light', [], facts, checkout=base, extra=candidate, copy='claim-review')
        if receipt['verdict'] != 'ACCEPT':
            raise Stop(FAILED, '独立会话退回了领取：' + dump(receipt['blocking']))
        sealed = self.commit_files({'claim.json': dump(claim), 'review.json': dump(receipt)},
                                   f'review {key} {claim["stage"]}', candidate)
        self.push([f'{sealed}:{CLAIMS}{key}'], f'{key} 已被他人先领取或更新')
        remember(self.home / 'claims' / f'{key}.json', claim)
        self.fetch()
        return claim

    def push(self, refspecs, lost):
        """Pushes without force and separates a lost race from permission, protection and network problems."""
        done = git(self.repo, 'push', '--porcelain', '--atomic', 'origin', *refspecs, check=False)
        if done.returncode == 0:
            return
        text = (done.stdout + done.stderr).strip()
        if re.search(r'non-fast-forward|fetch first|stale info|cannot lock ref|reference already exists', text):
            raise Stop(FAILED, f'{lost}。远端拒绝了非快进更新：{text[-400:]}')
        if re.search(r'protected branch|GH006|GH013|rule violations', text):
            raise Stop(ENVIRONMENT, f'远端分支保护拒绝了推送，请仓库管理员核对规则，本工具不修改保护设置：{text[-400:]}')
        if re.search(r'denied|403|Authentication|could not read Username|publickey', text):
            raise Stop(ENVIRONMENT, f'没有推送权限或凭据失效，请检查账号权限：{text[-400:]}')
        raise Stop(ENVIRONMENT, f'推送失败，可能是网络问题，稍后重新运行同一命令：{text[-400:]}')

    def claim(self, key, stage, hours, files=(), replace=False):
        base = self.fetch()
        ledger = self.ledger(base)
        if not rules.valid_key(key, ledger):
            raise Stop(FAILED, f'{key} 不是可领取的任务编号。产品验收项不在 Host 领取，工程建设用 ENG-<英文短名>')
        mine, remote = self.local_claim(key), self.claims().get(key, (None, None))[0]
        if mine and not rules.holder_problems(remote, mine['claim_id'], now()):
            say(f"继续使用已有领取 {mine['claim_id'][:8]}（阶段 {remote['stage']}，到期 {remote['expires_at']}）")
            return remote
        stage = stage if rules.is_card(key) else 'ENG'
        found = rules.stage_problems(key, stage, ledger, board) + rules.reserved_file_problems(key, files)
        reserved = rules.claim_files(key, ledger) or [path.removeprefix(rules.PREFIX) for path in files]
        if not reserved:
            raise Stop(FAILED, '工程建设领取需要用 --files 列出预计修改的文件')
        claim = rules.new_claim(key, stage, git(self.repo, 'config', 'user.name'), base, reserved, now(), hours, str(uuid.uuid4()),
                                (remote or {}).get('returned', []))
        if replace and remote:
            claim['replaces'] = remote['claim_id']
        found += rules.claim_conflicts(claim, [row for row, _ in self.claims().values()], now())
        if found:
            raise Stop(FAILED, rules.render(found))
        self.publish_claim(key, claim, base, 'claim')
        say(f"已领取 {key} {stage}，标识 {claim['claim_id'][:8]}，到期 {claim['expires_at']}")
        return claim

    def held(self, key):
        """Returns the remote claim of this checkout, or stops when it is no longer the current one."""
        mine, remote = self.local_claim(key), self.claims().get(key, (None, None))[0]
        found = rules.holder_problems(remote, (mine or {}).get('claim_id'), now())
        if found:
            raise Stop(FAILED, rules.render(found))
        return remote

    def renew(self, key, stage, hours, files=()):
        base = self.fetch()
        claim = self.held(key)
        if stage and stage != claim['stage']:
            # A later stage may rest on evidence that is committed here but not delivered yet.
            found = rules.stage_problems(key, stage, self.ledger('HEAD'), board)
            if found:
                raise Stop(FAILED, rules.render(found))
        if files:
            if rules.is_card(key):
                raise Stop(FAILED, '任务的预计文件由台账 permitted_scope 决定，不能另行指定')
            claim = dict(claim, files=[path.removeprefix(rules.PREFIX) for path in files])
            found = rules.reserved_file_problems(key, files) + rules.claim_conflicts(claim, [row for row, _ in self.claims().values()], now())
            if found:
                raise Stop(FAILED, rules.render(found))
        claim = dict(claim, stage=stage or claim['stage'], base=base, renewed_at=rules.stamp(now()),
                     expires_at=rules.stamp(now() + datetime.timedelta(hours=hours)))
        self.publish_claim(key, claim, base, 'renew')
        say(f"已续领 {key} {claim['stage']}，到期 {claim['expires_at']}")
        return claim

    def release(self, key):
        base = self.fetch()
        claim = dict(self.held(key), state='RELEASED', renewed_at=rules.stamp(now()))
        self.publish_claim(key, claim, base, 'release')
        (self.home / 'claims' / f'{key}.json').unlink()
        say(f'已释放 {key}')

    # --------------------------------------------------------------------------------------------- candidate

    def candidate(self, key, base):
        """Returns a clean commit that contains the current main; generated files never cause a conflict."""
        dirty = git(self.repo, 'status', '--porcelain')
        if dirty:
            raise Stop(FAILED, f'工作区有未提交内容，先按 [{key}] 提交：\n{dirty[:800]}')
        head = git(self.repo, 'rev-parse', 'HEAD')
        if git(self.repo, 'merge-base', '--is-ancestor', base, head, check=False).returncode == 0:
            return head
        done = git(self.repo, 'merge', '--no-edit', '-q', base, check=False)
        if done.returncode:
            conflicts = git(self.repo, 'diff', '--name-only', '--diff-filter=U').splitlines()
            real = [problem for name in conflicts for problem in self.join(name)]
            if not conflicts or real:
                git(self.repo, 'merge', '--abort', check=False)
                raise Stop(FAILED, '与最新 main 有真实冲突，已还原。运行 git merge origin/main，按各自任务范围解决后提交，再重新 submit：\n'
                           + '\n'.join(real or [done.stderr.strip()[-400:]]))
            self.regenerate(self.repo)
            git(self.repo, 'add', '-u')
            git(self.repo, 'commit', '-q', '--no-edit')
        else:
            self.regenerate(self.repo)
            if git(self.repo, 'status', '--porcelain'):
                git(self.repo, 'commit', '-q', '-a', '-m', f'chore(multisim): refresh generated views {self.mark(key)}')
        say(f'已合并最新 main {base[:12]}')
        return git(self.repo, 'rev-parse', 'HEAD')

    def join(self, name):
        """Resolves one conflicting shared register in the checkout; returns what the developer has to decide."""
        if name in rules.GENERATED:
            git(self.repo, 'checkout', '-q', '--theirs', '--', name)
            return []
        sides = [self.show(f':{side}', name) if self.show(f':{side}', name) is not None else '' for side in (1, 2, 3)]
        text, clashes = None, [name]
        if name == rules.LEDGER:
            data, clashes = rules.merge_records(*map(json.loads, sides))
            clashes = [f'{name} {field}' for field in clashes]
            text = dump(data)
        elif name in rules.REGISTRATION:
            text = rules.merge_sources(*sides)
            clashes = [] if text else [name]
        if not clashes:
            (self.repo / name).write_text(text, encoding='utf-8')
        return clashes

    @staticmethod
    def mark(key):
        return f'[{key}]' + ('[T3]' if rules.is_card(key) else '')

    def regenerate(self, place):
        for script in ('update_case_sources.py', 'test_flow_catalog.py', 'task_board.py'):
            done = run([sys.executable, '-B', Path(place) / SCRIPTS / script], place)
            if done.returncode:
                raise Stop(FAILED, f'{script} 无法重新生成视图：{(done.stdout + done.stderr)[-600:]}')

    def new_note(self, base, head, key):
        """
        Returns (path, note) of the handoff note of this delivery, or (None, None).

        The note is new and follows all earlier ones. Only when the last note on main never got a receipt, because it came
        there on another way, does the delivery continue that note: no later number may follow a note without a receipt.
        """
        numbers = lambda names: {name: found for name in names for found in [rules.RECORD.fullmatch(name)]
                                 if found and found['task'] == key and found['number'] and not found['receipt']}
        before, after = (numbers(git(self.repo, 'ls-tree', '-r', '--name-only', side, '--', f'{rules.NOTES}{key}').splitlines())
                         for side in (base, head))
        added, last = sorted(set(after) - set(before)), max(before, default=None)
        if last and self.show(base, last[:-5] + '.review.json') is None:
            added = [last] if not added and self.show(head, last) not in (None, self.show(base, last)) else []
        elif last and added and added[0] < last:
            added = []
        if len(added) != 1:
            return None, None
        return added[0], json.loads(self.show(head, added[0]))

    def precheck(self, key):
        """Applies the rules that need no build, beside a delivery that may be running."""
        base = self.fetch()
        self.held(key)
        with self.turn('check'):
            found, context = self.examine(key, base, self.candidate(key, base), copy='check')
        say(rules.render(found) if found else '范围、设计、交接记录和台账检查通过。提交时将运行：'
            + '、'.join(self.planned(key, context)))
        return FAILED if found else 0

    def examine(self, key, base, head, copy='candidate'):
        """Applies every rule that needs no build. Returns (problems, context for the review)."""
        place = self.clone(f'{copy}/repo', head, base)
        files = git(self.repo, 'diff', '--name-only', '--no-renames', base, head).splitlines()
        if not files:
            raise Stop(FAILED, '相对最新 main 没有改动')
        before, after = self.ledger(base), self.ledger(head)
        path, note = self.new_note(base, head, key)
        text = self.show(head, f'{rules.NOTES}{key}/design.json')
        design = json.loads(text) if text else None
        log = git(self.repo, 'log', '--no-merges', '--format=%H%x00%B%x01', f'{base}..{head}').split('\x01')
        commits = [tuple(entry.strip().split('\x00', 1)) for entry in log if entry.strip()]
        texts = lambda name: (self.show(base, name), self.show(head, name))
        found = rules.message_problems(key, commits) + rules.scope_problems(key, files, before, design, texts)
        found += rules.ledger_problems(key, board.plain(before), board.plain(after))
        found += [rules.problem('DLV-NOTE', name, '已审核的交接记录和回执不能改写', '权限指南 #delivery-record', '恢复原文，把变化写入新的交接记录')
                  for name in files if (rules.RECORD.fullmatch(name) or {'number': None})['number']
                  and name != path and self.show(base, name) is not None]
        headers = board.component_headers(after['tasks'].get(key) or {}, after.get('target_reverse', {}),
                                          [name.removeprefix(rules.PREFIX) for name in files])
        found += rules.note_problems(note, key, before, known_cases(place), bool(board.wired(place / rules.PREFIX, headers)))
        found += rules.completion_problems(key, (note or {}).get('scope'), before, after, board.governance.stage_claimed)
        stages = (note or {}).get('stages')
        stages = stages if rules.stated_stages(key, stages) else []
        code = [name for name in files if rules.is_production(name.removeprefix(rules.PREFIX))]
        if rules.is_card(key):
            for stage in stages:
                # T4 is what the independent session does; the card must be reviewable once T3 is in this candidate.
                if stage != 'T4' or 'T3' not in stages:
                    found += rules.stage_problems(key, stage, after, board)
            if code or 'T3' in stages:
                found += rules.design_problems(design, key, before, check_structure)
                try:
                    built = check_structure.gn_targets(place / rules.PREFIX / rules.SIM.rstrip('/'))
                    found += rules.design_drift(design, files, built)
                except ValueError as error:
                    found.append(rules.problem('DLV-GN', 'services/multisim/BUILD.gn', str(error),
                                               'check_structure.py gn_targets', '保持字面量列表'))
                if code and 'T3' not in stages:
                    found.append(rules.problem('DLV-NOTE', path or key, '改了生产代码但交接记录没有 T3', '任务准入 T3', '在 stages 写明 T3'))
        if rules.is_card(key) and note and not found:
            # What the receipt will prove has to hold before the review, exactly as if the ledger stated it.
            proposed = self.ledger(head, assume=path)
            rows = evidence.rows_of(proposed)
            found += [rules.problem('DLV-EVIDENCE', path, text, '测试工程指导 5.8 和 behavior_evidence.py',
                                    '补齐行为证据，或把 stages、scope 改为实际已证明的范围')
                      for text in board.task_problems(proposed) + evidence.progress_problems(proposed, rows)
                      + evidence.migration_problems(proposed, rows)]
        items = []
        for name in files:
            lost = rules.lost_expectations(*texts(name)) if '/test/cases/' in name and self.show(base, name) else []
            if lost:
                items.append({'digest': rules.digest(name + '\n'.join(lost)), 'target': name, 'requires': ['[expectation]'],
                              'detail': [f'删除或改写了 {len(lost)} 条既有断言，须证明没有削弱：', *lost[:40]]})
            blobs = [git(self.repo, 'rev-parse', '--verify', '-q', f'{side}:{name}', check=False).stdout for side in (base, head)]
            if name.startswith(rules.EVIDENCE) and blobs[0]:
                items.append({'digest': rules.digest(name + blobs[1]), 'target': name, 'requires': ['[evidence]'],
                              'detail': ['改写或删除了已有证据，须证明它属于本任务，且内容仍与原执行一致']})
        return found, {'files': files, 'note': note, 'note_path': path, 'design': design, 'items': items,
                       'before': before, 'after': after, 'place': place, 'stages': stages or ['ENG'], 'code': code}

    # ------------------------------------------------------------------------------------------------ checks

    def options(self, name):
        """Returns the build options of this machine for one working copy."""
        found = ['--jobs', self.jobs, '--out', self.home / name / 'out', '--output', self.home / name / 'results']
        gtest = sorted(DEPENDENCIES.glob('googletest-*/googletest'))
        for flag, path in (('--gtest-root', gtest[0].parent if gtest else None),
                           ('--openssl-root', DEPENDENCIES / 'openssl'), ('--runtime-root', DEPENDENCIES / 'runtime')):
            if path and path.is_dir():
                found += [flag, path]
        return found

    def command(self, check, place, key, context):
        test = [sys.executable, '-B', place / SCRIPTS / 'test.py']
        if check == 'board':
            return [sys.executable, '-B', place / SCRIPTS / 'task_board.py', '--check']
        if check == 'changes':
            return [sys.executable, '-B', REPO / SCRIPTS / 'decision_governance.py', 'check-changes', '--json']
        if check == 'documents':
            return [sys.executable, '-B', place / SCRIPTS / 'technical.py', '--only', *DOCUMENT_TESTS,
                    '--output', self.home / 'candidate' / 'results' / 'documents']
        if check == 'technical':
            return [sys.executable, '-B', place / SCRIPTS / 'technical.py', '--output', self.home / 'candidate' / 'results' / 'technical']
        if check == 'architecture':
            return [*test, 'architecture', '--own-checks', *self.options('candidate')]
        if check == 'baseline':
            return [sys.executable, '-B', place / SCRIPTS / 'run_architecture.py', '--replay-only',
                    '--output', self.home / 'candidate' / 'results' / 'baseline']
        if check == 'legacy_mutation':
            return [*test, 'legacy-mutation', '--backend', 'legacy', *self.options('candidate')]
        if check in ('target', 'legacy'):
            return [*test, 'all', '--backend', check, '--own-checks', *self.options('candidate')]
        if check == 'both':
            return [*test, 'run', '--backend', 'both', '--compare-with-oracle', *self.options('candidate')]
        if check == 'mutation':
            return [*test, 'mutation', '--filter', ':'.join(context['variants']), *self.options('candidate')]
        if check == 'admit':
            return [sys.executable, '-B', place / SCRIPTS / 'behavior_evidence.py', 'admit', '--task', key,
                    *[part for report in context['reports'] for part in ('--report', report)]]
        return [*test, check, *self.options('candidate')]

    def fingerprint(self, check, base, head, context=None):
        """Names the content that decides a check, so that an interrupted or merged delivery reuses valid results."""
        lines = git(self.repo, 'ls-tree', '-r', head).splitlines()
        records = check in (*HEAVY, 'mutation')
        kept = [line for line in lines if not (records and rules.is_record(line.split('\t')[1]))]
        # The variants come from the ledger, which is a record and does not count otherwise.
        variants = context['variants'] if check == 'mutation' else []
        return rules.digest('\n'.join([check, base if check in ('changes', 'admit') else '', *variants, *kept]))

    def earlier(self, name, mark, sources):
        """Returns the newest passing result of the same inputs whose log and report are still what was recorded."""
        for path in sorted(self.results.glob(f'{name}-{mark[:16]}-*.json'), key=lambda path: path.stat().st_mtime, reverse=True):
            row = inputs.load(path)
            # The reviewer compares the inputs with that commit; another clone of this machine may never have had it.
            if (row and row.get('mark') == mark and row.get('exit') == 0 and intact(row)
                    and git(self.repo, 'cat-file', '-e', f"{row['head']}^{{commit}}", check=False).returncode == 0
                    and (name not in inputs.BUILDS or not inputs.changed(row['sources'], sources))):
                return row
        return None

    def keep_result(self, row, mark, lines, place):
        """Stores a passing result with its inputs. One whose inputs are not known completely is not stored."""
        name, reads = row['name'], inputs.recorded(row['reads'], place)
        listed = run([sys.executable, '-B', place / SCRIPTS / 'gate_inputs.py', '--check', name, '--reads', row['reads']], place)
        if listed.returncode:
            raise Stop(FAILED, f'{name} 的输入清单不完整，把这些文件加入 gate_inputs.py：\n{(listed.stdout + listed.stderr)[-1500:]}')
        extra = inputs.undeclared(name, reads, {line.split('\t', 1)[1] for line in lines})
        sources = inputs.sources_of(name, self.home / 'candidate/out/build', place, lines, reads) if name in inputs.BUILDS else {}
        if extra or not reads or sources is None:
            say(f'  {name}: 结果只用于本次，不供以后沿用。' + (f"读取了 gate_inputs.py 清单之外的文件：{'、'.join(extra[:5])}" if extra
                                                 else '无法确定它的全部输入'))
            return
        remember(self.results / f"{name}-{mark[:16]}-{row['head'][:12]}.json", dict(row, mark=mark, sources=sources))

    def check(self, name, key, base, head, context):
        """Runs one gate on the candidate or returns the recorded result of the same content."""
        store = self.home / 'checks.json'
        known = json.loads(store.read_text()) if store.is_file() else {}
        mark = self.fingerprint(name, base, head, context)
        # Bound to the candidate, not to its content: these read the history or name the commit.
        reusable = name not in ('board', 'changes', 'admit', *inputs.READS)
        # The admission refuses a report of a commit outside the history, such as one that was amended since.
        if (reusable and mark in known and Path(known[mark]['log']).is_file()
                and git(self.repo, 'merge-base', '--is-ancestor', known[mark]['head'], head, check=False).returncode == 0):
            say(f"  {name}: 内容未变，沿用 {known[mark]['head'][:12]} 的结果（退出码 {known[mark]['exit']}）")
            self.times.book(name, 0, reused=True)
            return dict(known[mark], reused=True)
        command = self.command(name, context['place'], key, context)
        lines = git(self.repo, 'ls-tree', '-r', head).splitlines() if name in inputs.READS else []
        if lines:
            mark = inputs.mark(name, public(command, self.home), lines)
            kept = self.earlier(name, mark, inputs.split(name, lines)[1])
            if kept:
                say(f"  {name}: 输入未变，沿用 {kept['finished']} 在 {kept['head'][:12]} 上的通过结果，日志 {kept['log']}")
                self.times.book(name, 0, reused=True)
                return dict(kept, reused=True)
        log = self.home / 'logs' / f'{head[:12]}-{name}.log'
        log.parent.mkdir(exist_ok=True)
        environment = {key: value for key, value in os.environ.items() if not key.startswith('SIM_GOVERNANCE')}
        if name == 'changes':
            environment.update(SIM_GOVERNANCE_REPO=str(context['place']), SIM_GOVERNANCE_TRUSTED=base)
        reads = self.home / 'candidate/reads' / name
        if lines:
            shutil.rmtree(reads, ignore_errors=True)
            reads.mkdir(parents=True)
            environment.update(SIM_READ_RECORD=str(reads), PYTHONPATH=str(REPO / SCRIPTS / 'read_record'))
        say(f'  {name}: 开始')
        start = time.monotonic()
        with log.open('w') as stream:
            done = subprocess.run([str(part) for part in command], cwd=context['place'], stdout=stream,
                                  stderr=subprocess.STDOUT, env=environment)
        self.clear_raw_coverage()
        if not self.unmoved(context['place'], head):
            raise Stop(ENVIRONMENT, f"{name} 运行期间被检版本变了，结果不采用。重新运行同一命令。工作副本：{context['place']}")
        text = log.read_text(errors='replace')
        report = report_of(name, text)
        row = {'name': name, 'command': public(command, self.home), 'exit': done.returncode, 'head': head,
               'seconds': round(time.monotonic() - start), 'log': str(log), 'log_sha256': rules.digest(text)}
        if report:
            row.update(report=str(report), report_sha256=rules.digest(report.read_bytes()))
        row.update(finished=rules.stamp(now()), stages=times.parts_of(name, report or self.home / 'candidate/results' / name / 'none'))
        self.times.book(name, row['seconds'], parts=row['stages'])
        say(f"  {name}: 退出码 {row['exit']}，{row['seconds']} 秒")
        if lines and done.returncode == 0:
            self.keep_result(dict(row, reads=str(reads)), mark, lines, context['place'])
        if reusable and done.returncode == 0:
            remember(store, dict(known, **{mark: row}))
        return row

    def clear_raw_coverage(self):
        """
        Removes the raw coverage of finished runs; the merged profiles stay.

        Only the audits of the same run read it. A delivery leaves some 2 GB in its results, and a test program that a reviewer
        starts directly leaves 10 MB each time in the build folder.
        """
        for path in self.home.glob('*/**/*.profraw'):
            path.unlink(missing_ok=True)

    @contextlib.contextmanager
    def alone(self):
        """Lets one delivery at a time build on this machine; two full builds exhaust its memory. Yields whether it waited."""
        with self.machine_lock.open('a') as lock:
            waited = False
            try:
                fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
            except OSError:
                waited = True
                say('等待本机另一项交付完成')
                start = time.monotonic()
                fcntl.flock(lock, fcntl.LOCK_EX)
                self.times.book('排队', time.monotonic() - start)
            yield waited

    @staticmethod
    def planned(key, context):
        """Lists the gates of one delivery and keeps the variants that its evidence needs."""
        names, context['variants'] = rules.checks_for(context['files'], key), rules.variants_of(key, context['after'])
        if (context['note'] or {}).get('compatibility_claim'):
            names += [name for name in ('both',) if name not in names]
            names += ['mutation'] if context['variants'] else []
            names.append('admit')
        return names

    def run_checks(self, key, base, head, context):
        """Runs the gates that the changed files need. The exit code decides, not the number of passed cases."""
        names = self.planned(key, context)
        say('检查：' + '、'.join(names))
        rows = []
        for name in names:
            context['reports'] = [row['report'] for row in rows if row['name'] in ('both', 'mutation') and 'report' in row]
            row = self.check(name, key, base, head, context)
            rows.append(row)
            if name == 'changes':
                context['items'] += self.protected_changes(row)
            elif row['exit']:
                raise Stop(FAILED, f"{name} 未通过，退出码 {row['exit']}。先复现并归因，不能写成本次通过。日志：{row['log']}\n"
                           + Path(row['log']).read_text(errors='replace')[-1500:])
        return rows

    # ai-review:begin  What the reviewer is asked and how its session starts. Changes need the architecture owner.
    @staticmethod
    def protected_changes(row):
        """Turns the findings of the trusted change check into review items, or stops at the architecture owner."""
        try:
            result = json.loads(Path(row['log']).read_text())
        except ValueError:
            raise Stop(ENVIRONMENT, f"变更检查没有给出可读结果，日志：{row['log']}") from None
        broken = [entry for entry in result['findings'] if entry['severity'] == 'violation']
        if broken:
            raise Stop(FAILED, '\n'.join(f"[{entry['rule']}] {entry['message']}\n  处理：{'；'.join(entry['steps'])}" for entry in broken))
        reserved = [entry for entry in result['findings'] if entry['severity'] == 'review' and not entry.get('review')]
        if reserved:
            raise Stop(NEEDS_OWNER, '以下改动属于架构围栏或保留事项，独立审核不能放行：\n' + '\n'.join(
                f"[{entry['rule']}] {entry['message']}（{entry['file']}）" for entry in reserved)
                + '\n恢复这些内容即可继续交付其余部分。认为规则不合理时，用 task_board.py --objection-template 提出围栏异议。')
        faults = [entry['review'] for entry in result['findings'] if entry.get('review') and entry['review'].get('problem')]
        if faults:
            raise Stop(FAILED, '\n'.join(f"{entry['target']}：{entry['problem']}，恢复可信基线中的内容" for entry in faults))
        return [{'digest': entry['review']['digest'], 'target': entry['review']['target'],
                 'requires': entry['review']['requires'],
                 'detail': [f"{entry['rule']} {entry['title']}，用 git diff B C -- <文件> 查看"]}
                for entry in result['findings'] if entry.get('review')]

    # ------------------------------------------------------------------------------------------------ review

    def deciding(self, base, head):
        """Returns the files of a candidate that decide its own checks; see rules.deciding."""
        files = git(self.repo, 'diff', '--name-only', '--no-renames', base, head).splitlines()
        return rules.deciding(files, lambda path: (self.show(base, path), self.show(head, path)))

    @staticmethod
    def check_facts(checks, deciding):
        """Names every finished check with what proves it, so that the reviewer can compare instead of running it again."""
        facts = ('检查由可信基线中的 deliver.py 在隔离检出中启动，changes 用 B 的脚本，其余用 C 中的脚本。先核对结果属于 C：退出码、日志和报告的 '
                 'sha256，报告的 head 和 status。“沿用”表示 gate_inputs.py 列出的输入自该提交起没有变化，用 git diff --stat <该提交> C 核对。')
        # A script cannot vouch for its own change, so the reviewer may rely on the results only when both sides have the same.
        facts += (f"C 改了决定检查结论的这些文件：{'、'.join(deciding)}。用到它们的检查，退出码 0 不能单独作为依据：用 B 的脚本或反例确认检查没有被改弱，"
                  '有必要就重跑全量，在 full_runs 的 doubt 写明是哪个文件。检查结果：' if deciding else
                  '检查所用的脚本、规则、自测、配置和测试框架与 B 相同，登记文件最多只有新增，不要重跑全量：')
        lines = [facts]
        for row in checks:
            proof = f"，报告 {row['report']}，sha256 {row['report_sha256']}" if 'report' in row else ''
            lines.append(f"- {row['name']}：退出码 {row['exit']}，{'沿用' if row.get('reused') else '运行于'} {row['head']}，"
                         f"日志 {row['log']}，sha256 {row['log_sha256']}{proof}")
        return lines

    def spot_options(self, checks):
        """Lists the small parts of the finished checks that can be repeated alone, with their recorded result."""
        found = []
        options = ' '.join(map(str, self.options('review')))
        for row in checks:
            data = json.loads(Path(row['report']).read_text(encoding='utf-8')) if 'report' in row else {}
            for backend, report in (data.get('backend_reports') or {}).items():
                found += [{'check': row['name'], 'item': case['id'], 'recorded': case['status'], 'proof': case['id'],
                           'command': f"python3 -B {SCRIPTS}test.py run --backend {backend} --target {case['target']} "
                                      f"--filter '{case['id']}' {options}"}
                          for case in report['cases'] if case['timings']['process_seconds'] < 5]
            files = {}
            for part in data.get('commands') or []:
                if 'file' in part and part['file'] != 'test_g2a_source_tables.py':
                    files.setdefault(part['file'].removesuffix('.py'), []).append(part)
            found += [{'check': row['name'], 'item': name, 'proof': name,
                       'recorded': 'PASS' if all(part['status'] == 'PASS' for part in parts) else 'FAIL',
                       'command': f"python3 -B {SCRIPTS}technical.py --only {name} --output {self.home / 'review/results/spot'}"}
                      for name, parts in files.items() if len(parts) == 1 and parts[0].get('seconds', 0) < 40]
            if row['name'] == 'integrity':
                found.append({'check': 'integrity', 'item': 'integrity', 'recorded': 'PASS', 'proof': 'integrity',
                              'command': f"python3 -B {SCRIPTS}test.py integrity --output {self.home / 'review/results'}"})
        return found

    def prompt(self, binding, level, items, facts, place, number, checks=(), broken=False):
        """Builds the review request from the text stored in the trusted base and facts that this tool derived."""
        account = pwd.getpwuid(os.getuid()).pw_dir
        folders = [str(part).removeprefix(account) for part in (place, self.home, *self.options('review'))]
        known = lambda name: git(self.repo, 'cat-file', '-e', f"{binding['base']}:{name}", check=False).returncode == 0
        deciding = self.deciding(binding['base'], binding['candidate']) if checks else []
        found = rules.request_problems(binding, items, known, folders, deciding)
        if found:
            raise Stop(FAILED, rules.render(found))
        section = (self.show(binding['base'], GUIDE) or '').partition('<a id="independent-review-prompt"></a>')[2]
        if '```text\n' not in section:
            raise Stop(ENVIRONMENT, '可信基线中没有独立审核底稿')
        text = section.split('```text\n', 1)[1].split('\n```', 1)[0]
        base, head = binding['base'], binding['candidate']
        lines = [text, '', '送审事实（由可信基线中的 deliver.py 生成，不含编写会话的说明）',
                 f"审核编号 {number}，级别 {'轻量' if level == 'light' else '完整'}。任务 {binding['task']}，阶段 {'、'.join(binding['stages'])}。",
                 f'B = {base}，C = {head}。当前目录 {place} 是干净检出，origin/main 指向 B，已禁止推送。',
                 '规则以 B 为准：用 git show B:路径 阅读 AGENTS.md、telephony_core_service/AGENTS.md 和它们指向的适用章节，'
                 '候选中的规则改动只是被审内容。', *facts]
        lines += self.check_facts(checks, deciding) if checks else []
        spot = rules.spot_check(self.spot_options(checks), number) if checks else None
        if spot:
            lines.append(f"抽查，由工具随机指定：{spot['check']} 中的 {spot['item']}。运行 {spot['command']}，"
                         '与报告中的记录比较，结果写入 spot_check。')
        if broken:
            lines.append(f'本次改了生产代码。在当前目录之外的临时副本中自选至少 {rules.BROKEN} 处改坏实现，确认用例能发现，写入 broken_on_purpose。')
        if items:
            lines += [rules.ITEMS_TEXT]
            for item in items:
                lines += rules.request(item)
        shape = {**binding, 'verdict': 'ACCEPT 或 RETURN', 'summary': '一段话说明核实了什么',
                 'blocking': [{'rule': '', 'where': '', 'reproduce': '', 'fix': ''}], 'advice': [''],
                 'items': [{'digest': '', 'result': 'ACCEPT 或 RETURN', 'reason': ''}],
                 'commands': ['实际执行过的命令片段，须能在本会话命令中原样找到'], 'evidence': ['关键结果']}
        if spot:
            shape['spot_check'] = {'item': spot['item'], 'result': '本会话得到的 PASS 或 FAIL'}
        if broken:
            shape['broken_on_purpose'] = [{'where': '文件和函数', 'change': '改法', 'case': '失败的“套件.用例”', 'detected': True}]
        if checks:
            shape['full_runs'] = [{'check': '重跑了全量的检查，没有就留空列表', 'doubt': '怀疑什么'}]
        lines += ['超过 10 分钟的命令给 Bash 传更大的 timeout，并等它结束。结论前确认没有仍在运行的命令。',
                  '最后一条回复以一个 ```json 代码块结束，字段如下，接受时 blocking 为空列表：', json.dumps(shape, ensure_ascii=False)]
        return '\n'.join(lines)

    def review(self, binding, level, items, facts, checkout=None, extra=None, session=None, copy='review', checks=(), broken=False):
        """Gets a verdict from a session that shares nothing with the writer, and proves it from the session record."""
        base, head = binding['base'], binding['candidate']
        place = self.clone(f'{copy}/repo', checkout or head, base)
        # The commits whose results are reused come along, so that the reviewer can compare their inputs with C.
        for commit in sorted({row['head'] for row in checks if row.get('reused')} | ({extra} if extra else set())):
            git(place, 'fetch', '-q', self.repo, commit)
        package = self.home / 'review' / f'{head[:12]}.md'
        package.parent.mkdir(parents=True, exist_ok=True)
        stored = package.read_text(encoding='utf-8') if package.is_file() else ''
        number = re.search(r'^审核编号 ([0-9a-f-]{36})，', stored, re.M)
        # The writer can edit the stored request, so a session counts only for the request that these facts produce.
        prompt = self.prompt(binding, level, items, facts, place, number[1] if number else uuid.uuid4(), checks, broken)
        if session and prompt != stored:
            raise Stop(FAILED, f'送审包与 {head[:12]} 的送审事实不一致，候选已变化或送审包被改动，先重新运行 submit 取得新的送审包')
        store = package.with_suffix('.json')
        begun = json.loads(store.read_text(encoding='utf-8')) if store.is_file() and prompt == stored and not session else {}
        # A session that a limit, a crash or a shutdown interrupted on this very candidate goes on where it stopped.
        session_id = session or (begun.get('session') if begun.get('binding') == binding else None)
        follow_up = rules.RESUME_TEXT if not session and session_id and session_rows(session_id) else None
        malformed = False
        for attempt in range(3):
            if follow_up:
                self.launch(package, place, level, session_id, follow_up)
            elif not session:
                self.clone(f'{copy}/repo', checkout or head, base)
                prompt = self.prompt(binding, level, items, facts, place, uuid.uuid4(), checks, broken)
                session_id = str(uuid.uuid4())
                package.write_text(prompt, encoding='utf-8')
                remember(store, {'session': session_id, 'binding': binding})
                self.launch(package, place, level, session_id)
            rows = session_rows(session_id)
            found, seen = rules.session_facts(rows, prompt, str(place), by_hand=bool(session))
            if session_id == os.environ.get('CLAUDE_CODE_SESSION_ID'):
                found.append(rules.problem('DLV-SESSION', '审核会话', '编写会话不能审核自己的改动', '权限指南 #ai-review', '启动全新会话'))
            malformed = not found
            if not found:
                asked = {'spot': rules.spot_check(self.spot_options(checks), re.search(r'^审核编号 ([0-9a-f-]{36})，', prompt, re.M)[1]),
                         'broken': broken} if checks else None
                found = rules.verdict_problems(seen['verdict'], binding, items, seen['commands'], known_cases(place), asked)
            if git(place, 'rev-parse', 'HEAD') != (checkout or head):
                found.append(rules.problem('DLV-SESSION', '审核检出', '审核会话移动了被审版本', '权限指南 #ai-review', '重新审核'))
                malformed = False
            if not found:
                break
            say('审核结果不能采用：\n' + rules.render(found))
            # The work of the session stays valid; only the form of its answer is asked for again.
            follow_up = rules.CORRECT_TEXT if malformed else None
            store.unlink(missing_ok=True)
            if attempt == 2 or session and not malformed:
                raise Stop(ENVIRONMENT, f'没有取得有效的独立审核结论。送审包：{package}')
        store.unlink(missing_ok=True)
        verdict = seen['verdict']
        clean = lambda value: json.loads(public_text(json.dumps(value, ensure_ascii=False), self.home))
        return {'format': 'independent_review/1', 'task': binding['task'], 'stages': binding['stages'], 'level': level,
                'base': base, 'candidate': head, 'verdict': verdict['verdict'], 'summary': clean(verdict['summary']),
                'items': clean(verdict.get('items') or []), 'blocking': clean(verdict.get('blocking') or []),
                'advice': clean(verdict.get('advice') or []), 'evidence': clean(verdict.get('evidence') or []),
                'own_work': clean({name: verdict[name] for name in ('spot_check', 'broken_on_purpose', 'full_runs') if verdict.get(name)}),
                'commands': [{'command': clean(row['command'])[:300], 'ok': row['ok']} for row in seen['commands']][:80],
                'session': {'role': 'independent reviewer', 'id': session_id, 'reviewed_on': rules.stamp(now()),
                            'prompt_sha256': rules.digest(prompt),
                            'record_sha256': rules.digest(json.dumps(rows, sort_keys=True))}}

    def carry_facts(self, key, reviewed, pushed):
        """States what main and this change did since an accepted review, from the history alone; see rules.carry_problems."""
        (base, head), (fresh, merged) = reviewed, pushed
        names = lambda *sides: set(git(self.repo, 'diff', '--name-only', '--no-renames', *sides).splitlines())
        joined = git(self.repo, 'merge-tree', '--write-tree', '--name-only', '--no-messages', head, fresh, check=False)
        tree, *clashes = joined.stdout.split('\n\n')[0].splitlines() or ['']
        # Generated views are written again after every merge and may differ from a textual merge.
        clean = joined.returncode in (0, 1) and tree and set(clashes) <= rules.GENERATED
        related, files = set(), names(base, head)
        for side in (head, merged):
            listed = git(self.repo, 'ls-tree', '-r', '--name-only', side, '--', rules.PREFIX).splitlines()
            sources = {path: '' for path in listed if path.endswith(rules.SOURCE_SUFFIXES)}
            for line in git(self.repo, 'grep', '-E', r'^\s*#\s*include', side, '--', rules.PREFIX, check=False).stdout.splitlines():
                path, _, text = line.removeprefix(f'{side}:').partition(':')
                if path in sources:
                    sources[path] += text + '\n'
            related |= rules.related_sources(files, sources)
        before, mine, after, both = map(self.ledger, (base, head, fresh, merged))
        return {'conflict': not clean or bool(names(tree, merged) - rules.GENERATED),
                'same_change': self.change(base, head) == self.change(fresh, merged)
                               and files - rules.GENERATED == names(fresh, merged) - rules.GENERATED,
                'files': files, 'moved': names(base, fresh), 'related': related,
                'ledger': rules.changed_entries(before, after),
                'tasks': rules.concerned_tasks(key, rules.changed_entries(before, mine), (before, mine, after, both))}

    def carried(self, key, accepted, binding, level, items, returned):
        """Returns the accepted receipt for the merged candidate when nothing that the review looked at has changed."""
        old = accepted['binding']
        marks = lambda rows: sorted((row['digest'], *row['requires']) for row in rows)
        facts = self.carry_facts(key, (old['base'], old['candidate']), (binding['base'], binding['candidate']))
        why = rules.carry_problems({**facts, 'same_items': marks(items) == marks(accepted['items']),
                                    'same_returns': returned == accepted['returned'],
                                    'same_level': level == accepted['level'] and binding['stages'] == old['stages']})
        if why:
            say('main 前进后需要重新审核：\n' + '\n'.join(f'  {reason}' for reason in why[:12]))
            return None
        say(f"main 新增的提交与本次改动无关，沿用对 {old['candidate'][:12]} 的审核结论，检查已在 {binding['candidate'][:12]} 上通过")
        return {**accepted['receipt'], 'base': binding['base'], 'candidate': binding['candidate'],
                'reviewed': {'base': old['base'], 'candidate': old['candidate']}}

    def launch(self, package, place, level, session_id, follow_up=None):
        """Starts a session with the review request as its only input, or continues it with one of the constant texts."""
        if not shutil.which('claude'):
            raise Stop(ENVIRONMENT, f'本机没有 claude 命令。请在 {place} 中启动一个全新会话，中途不要输入任何内容：claude --safe-mode "$(cat {package})"，'
                       '结束后运行 deliver.py submit <任务> --session <会话编号>')
        # Nothing of the calling session may leak into the reviewer.
        environment = {key: value for key, value in os.environ.items()
                       if not key.startswith(('CLAUDE', 'AI_AGENT', 'SIM_GOVERNANCE'))}
        environment.update(BASH_MAX_TIMEOUT_MS=str(REVIEW_SECONDS * 1000), BASH_DEFAULT_TIMEOUT_MS='600000')
        base = ['claude', '-p', '--safe-mode', '--permission-mode', 'auto', '--disallowedTools', 'Bash(git push:*)', 'Agent',
                '--output-format', 'json']
        say(f"独立审核会话 {session_id[:8]}（{'轻量' if level == 'light' else '完整'}）{'继续' if follow_up else '开始'}")
        start = time.monotonic()
        for attempt in range(4):
            first = not follow_up and (attempt == 0 or not session_rows(session_id))
            command = [*base, '--session-id', session_id] if first else [*base, '--resume', session_id]
            text = (package.read_text(encoding='utf-8') if first else
                    follow_up if follow_up and attempt == 0 else rules.RESUME_TEXT)
            try:
                done = subprocess.run(command, cwd=place, input=text, text=True, capture_output=True, env=environment,
                                      timeout=REVIEW_SECONDS)
            except subprocess.TimeoutExpired:
                raise Stop(ENVIRONMENT, f'独立审核会话 {session_id} 超过 {REVIEW_SECONDS} 秒') from None
            if done.returncode == 0:
                say(f'独立审核会话结束，{round(time.monotonic() - start)} 秒')
                return
            try:
                reason = str(json.loads(done.stdout).get('result'))
            except ValueError:
                reason = (done.stderr or done.stdout).strip()
            if attempt == 3 or re.search(r'\blimit\b', reason):
                raise Stop(ENVIRONMENT, f'独立审核会话 {session_id[:8]} 中断：{reason[-200:]}\n没有结论，不能推送。'
                                        '恢复后重新运行同一命令，会在原审核会话中继续')
            say(f'独立审核会话中断（{reason[-200:]}），稍后继续')
            time.sleep(30 * (attempt + 1))

    # ai-review:end

    # ------------------------------------------------------------------------------------------------ submit

    def submit(self, key, keep=False, session=None):
        """Delivers one card; a second delivery from this checkout waits for its turn."""
        with self.turn('submit'), contextlib.ExitStack() as machine:
            machine.callback(lambda: say(self.times.render()))
            return self.deliver(key, keep, session, machine)

    def deliver(self, key, keep, session, machine):
        """The delivery path: hold the claim, build the candidate, check, review, seal, push, report."""
        placed, accepted = False, None
        for _ in range(6):
            self.times.rounds += 1
            base = self.fetch()
            self.follow_rules(base)
            self.store_returns(key)
            claim = self.held(key)
            head = self.candidate(key, base)
            say(f'基线 B {base}\n候选 C {head}')
            found, context = self.examine(key, base, head)
            if not rules.is_card(key):
                found += rules.reserved_problems(key, context['files'], claim['files'])
            if rules.is_card(key) and rules.STAGES.index(claim['stage']) < max(
                    [rules.STAGES.index(stage) for stage in context['stages'] if stage in rules.STAGES[:3]], default=0):
                found.append(rules.problem('DLV-CLAIM', key, f"领取阶段 {claim['stage']} 不覆盖本次交付的 {context['stages']}",
                                           '任务领取说明 #claim', f'运行 deliver.py renew {key} --stage T3'))
            if found:
                raise Stop(FAILED, rules.render(found))
            level = rules.review_level(context['files'], context['note'])
            if not placed and (level == 'full' or set(self.planned(key, context)) & {*HEAVY, 'mutation'}):
                # Kept from here to the push: a delivery in between would make every check and the review start again.
                placed = True
                if machine.enter_context(self.alone()):
                    say('轮到本次交付，从最新 main 开始')
                    continue
            returned = self.returned(key, base, head, context['files'])
            checks = self.run_checks(key, base, head, context)
            binding = {'task': key, 'stages': context['stages'], 'base': base, 'candidate': head}
            facts = [f"交接记录 {context['note_path']}，设计 docs/deliveries/{key}/design.json（{'有' if context['design'] else '无'}）。",
                     f"改动 {len(context['files'])} 个文件，用 git diff --stat B C 查看。",
                     '需要的材料都在当前目录、下列日志和报告中。不要扫描整个磁盘，挂载的 Windows 盘很慢。']
            if returned:
                facts.append('以下是本任务，以及改过相同文件的其他任务（写明 task）尚未解决的独立审核退回。'
                             '逐条核实在本候选中是否已解决或不涉及，否则再次退回：\n' + dump(
                                 [{'task': row.get('task', key), 'candidate': row['candidate'], 'blocking': row['blocking']}
                                  for row in returned]))
            if rules.is_card(key):
                facts.append(f'任务材料：python3 -B {SCRIPTS}task_board.py --task {key} --json。范围和验收以 B 中的台账为准。')
            if level == 'full':
                facts.append('本机构建参数：' + ' '.join(map(str, self.options('review')))
                             + '。一次只运行一个构建或变异命令，一个编译步骤最多约占 1.5 GB 内存。')
            else:
                facts.append('只有状态或文档改动。只检查实际涉及的字段、状态转换、引用和范围，不需要跑业务全量。')
            receipt = self.carried(key, accepted, binding, level, context['items'], returned) if accepted else None
            if not receipt:
                start = time.monotonic()
                try:
                    receipt = self.review(binding, level, context['items'], facts, session=session, checks=checks,
                                          broken=bool(context['code']))
                finally:
                    self.clear_raw_coverage()
                self.times.book('审核会话', time.monotonic() - start)
                accepted = {'receipt': receipt, 'binding': binding, 'level': level, 'items': context['items'], 'returned': returned}
            session = None
            if receipt['verdict'] != 'ACCEPT':
                say('独立审核退回。修复、回归并提交后重新 submit：\n' + dump(receipt['blocking']) + '\n说明：' + receipt['summary'])
                self.remember_return(key, receipt)
                return FAILED
            receipt['returned_before'] = returned
            receipt['checks'] = [{name: row[name] for name in ('name', 'command', 'exit', 'seconds', 'head', 'log_sha256',
                                                               'report_sha256', 'finished', 'reused', 'stages') if name in row}
                                 for row in checks]
            receipt['timings'] = self.times.summary()
            sealed = self.seal(key, base, head, context, receipt)
            if self.fetch() != base:
                say('审核期间远端 main 已前进，合并后补跑检查，并判断审核结论能否沿用')
                continue
            tip = self.claims()[key][1]
            state = dict(self.held(key), returned=[], base=sealed, renewed_at=rules.stamp(now()), state='ACTIVE' if keep else 'RELEASED')
            proof = {'format': 'claim_transition/1', 'verdict': 'ACCEPT', 'delivered': sealed, 'candidate': head,
                     'session': receipt['session']}
            mark = self.commit_files({'claim.json': dump(state), 'review.json': dump(proof)}, f'deliver {key}', tip)
            try:
                self.push([f'{sealed}:refs/heads/main', f'{mark}:{CLAIMS}{key}'], '远端先有新提交或领取已变化')
            except Stop as lost:
                if lost.code == FAILED:
                    say(str(lost))
                    continue
                raise
            return self.finish(key, base, sealed, mark, keep, context, receipt)
        raise Stop(ENVIRONMENT, '远端持续有新提交，候选已保留在本地，稍后重新运行 submit')

    def change(self, base, head, own=True):
        """Names what a candidate changes, whatever others added to main; own=False leaves the delivery records out."""
        names = sorted(rules.GENERATED) + ([] if own else [rules.NOTES])
        text = git(self.repo, 'diff', '--no-color', '--no-ext-diff', '--no-renames', '--text', '-U0', base, head, '--', '.',
                   *[f':(exclude){name}' for name in names])
        # Without line numbers and blob names, but with every blank: indentation is a change of meaning in Python.
        lines = [line for line in text.splitlines() if not re.match(r'index |@@ ', line)]
        return rules.digest('\n'.join(lines).encode('utf-8', 'surrogateescape')) if lines else ''

    def remember_return(self, key, receipt):
        """Writes down a returned review before anything else can fail, then stores it with the claim."""
        base, head = receipt['base'], receipt['candidate']
        remember(self.home / 'returned' / key / f'{head[:12]}.json', {
            'change': self.change(base, head), 'content': self.change(base, head, own=False), 'candidate': head,
            'session': receipt['session'], 'blocking': receipt['blocking'],
            'files': rules.own_files(git(self.repo, 'diff', '--name-only', '--no-renames', base, head).splitlines())})
        self.store_returns(key)

    def store_returns(self, key):
        """
        Appends returned reviews to the remote claim, whoever holds it by now, so that they reach the next review.

        The claim may have expired or moved to another checkout while the review ran.
        """
        for path in sorted((self.home / 'returned' / key).glob('*.json')):
            row = json.loads(path.read_text(encoding='utf-8'))
            for attempt in range(5):
                self.fetch()
                claim, tip = self.claims()[key]
                if row in claim.get('returned', []):
                    break
                proof = {'format': 'claim_transition/1', 'verdict': 'RETURN', 'candidate': row['candidate'], 'session': row['session']}
                state = dict(claim, returned=[*claim.get('returned', []), row])
                mark = self.commit_files({'claim.json': dump(state), 'review.json': dump(proof)}, f'return {key}', tip)
                try:
                    self.push([f'{mark}:{CLAIMS}{key}'], '领取已变化')
                    break
                except Stop as lost:
                    if lost.code != FAILED or attempt == 4:
                        raise
            path.unlink()
        self.fetch()

    def returned(self, key, base, head, files):
        """
        Returns the open returned reviews of this task and those of other tasks that changed the same files.

        The same content is not reviewed again, whatever its task is called.
        """
        claims, content = {name: claim for name, (claim, _) in self.claims().items()}, self.change(base, head, own=False)
        rows = claims[key].get('returned', [])
        if self.change(base, head) in [row['change'] for row in rows]:
            raise Stop(FAILED, '候选与被退回的版本相比没有改动，不重新审核。先修复退回的问题。不认同时在交接记录中写明依据和证据再送审')
        # A receipt on main lists the returned reviews that its session has answered.
        others = [dict(row, task=name) for name, claim in claims.items() if name != key for row in claim.get('returned', [])
                  if git(self.repo, 'grep', '-qF', row['session']['id'], base, '--', rules.NOTES, check=False).returncode]
        same = [row['task'] for row in others if content and content == row['content']]
        if same:
            raise Stop(FAILED, f'同样的改动已在 {same[0]} 中被退回，换编号不重新审核。在 {same[0]} 下修复后送审')
        return rows + [row for row in others if set(row.get('files', [])) & set(rules.own_files(files))]

    def follow_rules(self, base):
        """Continues with the scripts of a newer main when main moved while this delivery was running."""
        names = [SCRIPTS.rstrip('/'), GUIDE]
        if REPO != self.repo and any(git(REPO, 'rev-parse', f'HEAD:{name}') != git(self.repo, 'rev-parse', f'{base}:{name}')
                                     for name in names):
            say('main 中的交付规则已更新，改用新规则继续')
            use_trusted_copy(self, sys.argv[3:])

    def seal(self, key, base, head, context, receipt):
        """Adds the receipt and the views derived from it, and proves that nothing else changed after the review."""
        place = self.clone('candidate/repo', head, base)
        name = (context['note_path'] or f'{rules.NOTES}{key}/000.json')[:-5] + '.review.json'
        (place / name).write_text(quotable(dump(receipt), name, place), encoding='utf-8')
        self.regenerate(place)
        git(place, 'add', '--', name, *sorted(rules.STATUS_VIEWS))
        author = [part for field in ('user.name', 'user.email')
                  for part in ('-c', f"{field}={git(self.repo, 'config', field)}")]
        stages = ''.join(f'[{stage}]' for stage in context['stages'] if stage != 'ENG')
        git(place, *author, 'commit', '-q', '-m', f"docs(multisim): record independent review [{key}]{stages}\n\n"
            f"Candidate: {head}\nReview-Session: {receipt['session']['id']}")
        if git(place, 'status', '--porcelain'):
            raise Stop(FAILED, '生成视图之外还有文件变化：' + git(place, 'status', '--porcelain'))
        sealed = git(place, 'rev-parse', 'HEAD')
        git(self.repo, 'fetch', '-q', place, sealed)
        self.verify_seal(sealed, head, name)
        done = run([sys.executable, '-B', place / SCRIPTS / 'task_board.py', '--check'], place)
        if done.returncode:
            raise Stop(FAILED, f'回执加入后台账检查失败：{(done.stdout + done.stderr)[-600:]}')
        return sealed

    def verify_seal(self, sealed, head, receipt):
        rows = [tuple(line.split('\t')) for line in
                git(self.repo, 'diff', '--name-status', '--no-renames', head, sealed).splitlines()]
        found = rules.after_review_problems(rows, receipt)
        parents = git(self.repo, 'show', '-s', '--format=%P', sealed).split()
        stored = json.loads(self.show(sealed, receipt) or '{}')
        if parents != [head] or stored.get('candidate') != head or stored.get('verdict') != 'ACCEPT':
            found.append(rules.problem('DLV-RECEIPT', receipt, '回执与被审候选不一致', '权限指南 #ai-review', '重新审核'))
        if found:
            raise Stop(FAILED, rules.render(found))

    def verify_carried(self, receipt):
        """Proves again, from the history alone, that a review of an earlier version could be kept for the pushed one."""
        old = receipt.get('reviewed')
        if not old:
            return
        sides = (old['base'], old['candidate']), (receipt['base'], receipt['candidate'])
        if any(git(self.repo, 'merge-base', '--is-ancestor', early, late, check=False).returncode for early, late in (
                (old['base'], old['candidate']), (old['base'], receipt['base']), (old['candidate'], receipt['candidate']))):
            raise Stop(FAILED, '回执沿用的审核版本不在历史中')
        why = rules.carry_problems({**self.carry_facts(receipt['task'], *sides),
                                    'same_items': True, 'same_returns': True, 'same_level': True})
        if why:
            raise Stop(FAILED, '回执沿用了旧的审核结论，但条件不成立：' + why[0])

    def finish(self, key, base, sealed, mark, keep, context, receipt):
        """Verifies the remote and tells the next developer what this delivery changed."""
        listed = dict(reversed(line.split('\t')) for line in
                      git(self.repo, 'ls-remote', 'origin', 'refs/heads/main', CLAIMS + key).splitlines())
        self.fetch()
        contained = git(self.repo, 'merge-base', '--is-ancestor', sealed, 'refs/remotes/origin/main', check=False).returncode == 0
        if not contained or listed.get(CLAIMS + key) != mark:
            raise Stop(ENVIRONMENT, f'推送后核对不一致，请人工查看远端：{listed}')
        if git(self.repo, 'merge', '-q', '--ff-only', sealed, check=False).returncode:
            say('本地检出有其他改动，没有自动快进。远端已完成，稍后运行 git merge --ff-only origin/main')
        if not keep:
            (self.home / 'claims' / f'{key}.json').unlink(missing_ok=True)
        after = self.ledger(sealed)
        after['_source']['tree'] = self.home / 'candidate/repo' / rules.PREFIX
        say(f"已推送 main {sealed}（候选 {receipt['candidate'][:12]}，审核会话 {receipt['session']['id'][:8]}）")
        say(board.render_change(context['before'], after, key, [path.removeprefix(rules.PREFIX) for path in context['files']],
                                self.active_claims()))
        return 0

    def active_claims(self):
        return {name: row for name, (row, _) in self.claims().items() if rules.active(row, now())}

    # ------------------------------------------------------------------------------------------------- views

    def next(self, as_json):
        view = board.next_view(self.ledger(self.fetch()), self.active_claims())
        say(json.dumps(view, ensure_ascii=False, indent=2) if as_json else board.render_next(view))
        return 0

    def status(self, key, as_json):
        """Shows where a task stands after an interruption and what to run next."""
        base = self.fetch()
        remote, mine = self.claims().get(key, (None, None))[0], self.local_claim(key)
        head = git(self.repo, 'rev-parse', 'HEAD')
        valid = bool(mine) and not rules.holder_problems(remote, mine['claim_id'], now())
        ahead = git(self.repo, 'rev-list', '--count', f'{base}..{head}')
        behind = git(self.repo, 'rev-list', '--count', f'{head}..{base}')
        dirty = bool(git(self.repo, 'status', '--porcelain'))
        job = self.job(key)
        stage = board.start_stage(key, self.ledger(base)) if rules.is_card(key) else 'T1'
        step = (f'deliver.py submit {key}' if job and job['state'] == 'RUNNING' else (f'deliver.py claim {key} --stage {stage}' if stage else '没有可领取的阶段')
                if not valid else '提交工作区改动' if dirty else f'deliver.py submit {key}' if ahead != '0' else
                f'task_board.py --task {key} --next')
        view = {'task': key, 'main': base, 'head': head, 'ahead': int(ahead), 'behind': int(behind), 'dirty': dirty,
                'claim': remote, 'held_here': valid, 'job': job, 'next': step}
        say(json.dumps(view, ensure_ascii=False, indent=2) if as_json else
            f"{key}\n  main {base[:12]}，本地 {head[:12]}，领先 {ahead}，落后 {behind}，{'有' if dirty else '无'}未提交改动\n"
            f"  领取：{(remote['holder'] + ' ' + remote['stage'] + ' ' + remote['state'] + '，到期 ' + remote['expires_at']) if remote else '无'}"
            f"，本检出{'持有' if valid else '不持有'}\n  任务进程：{job['state'] if job else '无'}\n  下一步：{step}")
        return 0

    def write_note(self, key, stages):
        base = self.fetch()
        ledger = self.ledger(base)
        if not rules.valid_key(key, ledger):
            raise Stop(FAILED, f'{key} 不是任务编号')
        folder = self.repo / rules.NOTES / key
        folder.mkdir(parents=True, exist_ok=True)
        numbers = [int(path.stem) for path in folder.glob('[0-9][0-9][0-9].json')]
        last = f'{rules.NOTES}{key}/{max(numbers, default=0):03d}'
        # A note that only this checkout has may still be under review; the next one can be drafted meanwhile.
        if self.show(base, last + '.json') is not None and self.show(base, last + '.review.json') is None:
            say(f'{last}.json 已在 main 但还没有回执，后面不能再编号。把 stages 和内容改为本次交付的实际情况，与本次改动一起提交')
            return 0
        path = folder / f'{max(numbers, default=0) + 1:03d}.json'
        path.write_text(dump(rules.note_template(key, stages if rules.is_card(key) else ['ENG'])), encoding='utf-8')
        say(f'已生成 {path.relative_to(self.repo)}，填写后与本次改动一起提交')
        return 0

    def audit(self, since=None):
        """Walks main backwards: each delivered tip must be a receipt whose candidate covers everything since its base."""
        tip, found, seen, own = self.fetch(), [], 0, []
        while tip and self.show(tip, SCRIPTS + 'deliver.py') is not None and tip != since:
            parents = git(self.repo, 'show', '-s', '--format=%P', tip).split()
            added = [line.split('\t')[1] for line in
                     git(self.repo, 'show', '--first-parent', '-m', '--format=', '--name-status', '--no-renames', tip).splitlines()
                     if line.startswith('A\t') and line.endswith('.review.json')]
            try:
                if len(added) != 1 or len(parents) != 1:
                    raise Stop(FAILED, '不是审核回执提交')
                receipt = json.loads(self.show(tip, added[0]))
                self.verify_seal(tip, parents[0], added[0])
                if git(self.repo, 'merge-base', '--is-ancestor', receipt['base'], tip, check=False).returncode:
                    raise Stop(FAILED, '回执的基线不在历史中')
                self.verify_carried(receipt)
                if receipt['session']['role'] == 'independent reviewer':
                    seen += 1
                else:
                    own.append((tip, receipt['task']))
                tip = receipt['base']
            except (Stop, ValueError, KeyError) as error:
                found.append((tip, str(error).split('\n')[0]))
                tip = parents[0] if parents else None
        say(f'main 历史核对：{seen} 次交付有独立审核回执，{len(own)} 次由交付会话自审，{len(found)} 个提交没有')
        for commit, task in own:
            say(f'  {commit[:12]} 自审 {task}')
        for commit, reason in found:
            say(f'  {commit[:12]} {reason}')
        return FAILED if found else 0

    # --------------------------------------------------------------------------------------------- background job

    def job(self, key):
        path = self.home / 'jobs' / f'{key}.json'
        if not path.is_file():
            return None
        job = json.loads(path.read_text(encoding='utf-8'))
        if job['state'] == 'RUNNING' and not alive(job['pid']):
            job['state'] = 'INTERRUPTED'
        return job

    def attend(self, key, arguments, wait):
        """Runs submit in its own process so that a closed terminal or a tool time limit does not lose the work."""
        job, head = self.job(key), git(self.repo, 'rev-parse', 'HEAD')
        path = self.home / 'jobs' / f'{key}.json'
        log = self.home / 'jobs' / f'{key}.log'
        if job and job['state'] == 'RUNNING' and job['head'] != head and not self.moved_by_job(job, head):
            os.killpg(job['pid'], signal.SIGTERM)
            say('候选已变化，旧的提交过程已停止')
            job = None
        if not job or job['state'] != 'RUNNING':
            path.parent.mkdir(exist_ok=True)
            with log.open('w') as stream:
                child = subprocess.Popen([sys.executable, '-B', __file__, '--repo', self.repo, '_work', *arguments],
                                         cwd=self.repo, stdout=stream, stderr=subprocess.STDOUT, stdin=subprocess.DEVNULL,
                                         start_new_session=True)
            remember(path, {'pid': child.pid, 'state': 'RUNNING', 'head': head, 'log': str(log)})
        shown, limit = 0, time.monotonic() + wait
        while True:
            job = self.job(key)
            text = log.read_text(encoding='utf-8', errors='replace')
            if text[shown:]:
                print(text[shown:], end='', flush=True)
                shown = len(text)
            if job['state'] != 'RUNNING':
                if job['state'] == 'INTERRUPTED':
                    say(f'提交过程意外结束，重新运行同一命令会从已有结果继续。日志：{log}')
                return job.get('exit', ENVIRONMENT)
            if time.monotonic() > limit:
                say(f'仍在进行。重新运行同一命令继续等待：deliver.py submit {key}。日志：{log}')
                return RUNNING
            time.sleep(2)

    def moved_by_job(self, job, head):
        """A merge that the running submit made itself is not a new candidate of the writer."""
        return f'候选 C {head}' in Path(job['log']).read_text(encoding='utf-8', errors='replace')

    def work(self, key, keep, session):
        """Body of the background process: records the exit code whatever happens."""
        path = self.home / 'jobs' / f'{key}.json'
        code = ENVIRONMENT
        try:
            code = guarded(lambda: self.submit(key, keep, session))
        finally:
            job = json.loads(path.read_text(encoding='utf-8')) if path.is_file() else {'log': '', 'head': ''}
            remember(path, dict(job, pid=os.getpid(), state='DONE', exit=code))
        return code


def known_cases(place):
    """Returns every GoogleTest case that a checkout defines."""
    return {'.'.join(match) for source in (place / rules.PREFIX / rules.TEST / 'cases').rglob('*') if source.suffix in ('.cpp', '.h')
            for match in re.findall(r'(?m)^\s*TEST(?:_F|_P)?\s*\(\s*(\w+)\s*,\s*(\w+)\s*\)', source.read_text(errors='replace'))}


def session_rows(session_id):
    """Reads the record of one session on this machine."""
    paths = sorted(SESSIONS.glob(f'*/{session_id}.jsonl')) if re.fullmatch('[0-9a-f-]{36}', session_id) else []
    rows = []
    for line in paths[0].read_text(encoding='utf-8').splitlines() if len(paths) == 1 else []:
        try:
            rows.append(json.loads(line))
        except ValueError:
            continue
    return rows


def public_text(text, home):
    """Removes machine paths and mail addresses before anything enters the repository."""
    text = text.replace(str(home), '<delivery>').replace(str(Path.home()), '~')
    return re.sub(r'[\w.+-]+@[\w-]+\.[\w.]+', '<mail>', re.sub(r'/(?:home|Users|root)/[^/\s"\']+', '~', text))


def quotable(text, name, place):
    """Takes unresolved document paths in a receipt apart: a reviewer may quote a wrong path, main must not refer to it."""
    existing = documents.git_paths(place)
    folders = {str(parent) for path in existing for parent in Path(path).parents}
    anchors = lambda path: documents.markdown_anchors((place / path).read_text(encoding='utf-8', errors='replace'))
    lines = lambda path: len((place / path).read_bytes().splitlines())
    for _, target, kind in list(documents.references(name, text, None)):
        answer = documents.resolve(name, target, kind, existing, folders, anchors, lines, None, lambda *_: False)
        if answer and answer[0] in ('R1', 'R2'):
            text = text.replace(target, re.sub('[/#]', ' ', target))
    return text


def public(command, home):
    return public_text(' '.join('python3' if str(part) == sys.executable else str(part) for part in command), home)


def dump(value):
    return json.dumps(value, ensure_ascii=False, indent=2) + '\n'


def remember(path, value):
    """Replaces a local state file in one step."""
    path.parent.mkdir(parents=True, exist_ok=True)
    fresh = path.with_suffix('.new')
    fresh.write_text(dump(value), encoding='utf-8')
    fresh.replace(path)


def alive(pid):
    try:
        state = Path(f'/proc/{pid}/stat')
        return not state.is_file() and os.kill(pid, 0) is None or state.is_file() and state.read_text().split(') ')[-1][0] != 'Z'
    except (OSError, ProcessLookupError):
        return False


def guarded(action):
    try:
        return action() or 0
    except Stop as stop:
        say(str(stop))
        return stop.code


def use_trusted_copy(delivery, arguments):
    """Replaces this process by the scripts of the current origin/main."""
    base = delivery.fetch()
    if delivery.show(base, SCRIPTS + 'deliver.py') is None:
        raise Stop(ENVIRONMENT, '可信基线 origin/main 中没有交付入口')
    place = delivery.home / 'trusted' / base[:12]
    if REPO == place:
        return
    ready = lambda: (place / '.complete').is_file() and delivery.unmoved(place, base)
    if not ready():
        with delivery.turn('trusted'):
            if not ready():
                shutil.rmtree(place, ignore_errors=True)
                delivery.clone(f'trusted/{base[:12]}', base, base)
                (place / '.complete').write_text(base)
    environment = {key: value for key, value in os.environ.items() if not key.startswith('SIM_GOVERNANCE')}
    os.execve(sys.executable, [sys.executable, '-B', str(place / SCRIPTS / 'deliver.py'), '--repo', str(delivery.repo),
                               *arguments], environment)


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--repo', type=Path, default=REPO, help='checkout to deliver (default: this one)')
    commands = parser.add_subparsers(dest='command', required=True)
    for name in ('next', 'audit'):
        commands.add_parser(name).add_argument('--json', action='store_true')
    for name in ('claim', 'renew', 'release', 'status', 'note', 'check', 'submit', '_work'):
        entry = commands.add_parser(name)
        entry.add_argument('task')
        if name in ('claim', 'renew'):
            entry.add_argument('--stage', choices=rules.STAGES, default='T1' if name == 'claim' else None)
            entry.add_argument('--hours', type=int, default=24)
            entry.add_argument('--files', nargs='+', default=[], help='ENG work: all files that will be changed')
        if name == 'claim':
            entry.add_argument('--replace', action='store_true', help='take over your own claim from another session or checkout')
        if name == 'status':
            entry.add_argument('--json', action='store_true')
        if name == 'note':
            entry.add_argument('--stages', default='T1', help='comma separated, for example T2,T3,T4')
        if name in ('submit', '_work'):
            entry.add_argument('--keep', action='store_true', help='keep the claim for further work on this card')
            entry.add_argument('--session', help='session number of a review that was started by hand')
        if name == 'submit':
            entry.add_argument('--wait', type=int, default=540, help='seconds to follow the work before returning 75')
    args = parser.parse_args()

    def act():
        delivery = Delivery(args.repo)
        use_trusted_copy(delivery, sys.argv[1:] if '--repo' not in sys.argv else sys.argv[3:])
        if args.command == 'next':
            return delivery.next(args.json)
        if args.command == 'audit':
            return delivery.audit()
        if args.command == 'claim':
            return delivery.claim(args.task, args.stage, args.hours, args.files, args.replace) and 0
        if args.command == 'renew':
            return delivery.renew(args.task, args.stage, args.hours, args.files) and 0
        if args.command == 'release':
            return delivery.release(args.task)
        if args.command == 'status':
            return delivery.status(args.task, args.json)
        if args.command == 'note':
            return delivery.write_note(args.task, args.stages.split(','))
        if args.command == 'check':
            return delivery.precheck(args.task)
        if args.command == 'submit':
            options = (['--keep'] if args.keep else []) + (['--session', args.session] if args.session else [])
            return delivery.attend(args.task, [args.task, *options], args.wait)
        return delivery.work(args.task, args.keep, args.session)

    return guarded(act)


if __name__ == '__main__':
    sys.exit(main())
