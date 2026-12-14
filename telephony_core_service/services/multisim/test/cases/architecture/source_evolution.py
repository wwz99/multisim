"""Verify active AF-2 inputs and replay the frozen layout comparisons."""
import hashlib
import json
import subprocess
from pathlib import Path


def load_manifest(name):
    return json.loads(Path(__file__).with_name(name + '_source_evolution.json').read_text())


def source_additions():
    return {name for stage in ('af2_m6', 'af2_m7b', 'af2_m9_d02_transport', 'af2_m9_d03_iccid', 'af2_m9_d03_pin',
                               'af2_m9_d04_ef', 'p6_2_t01_a')
            for name in load_manifest(stage)['added']}


def primary_replacement_predecessors(source, repo, overlay):
    """Replay the exact Primary replacement and Stop fixture changes across the frozen checks."""
    evolution = load_manifest('linux_primary_replacement')
    predecessors = verified_primary_inputs(source, repo, evolution, overlay)
    if (source / 'test').is_dir():
        predecessors.update(verified_primary_inputs(source, repo, evolution['fixture'], overlay))
    return predecessors


def verified_primary_inputs(source, repo, evolution, overlay):
    """Read an exact predecessor only after validating both committed and live inputs."""
    from check_directory_migration import committed_inputs

    baseline, commit = evolution['baseline'], evolution['commit']
    prefix = evolution['source_root']
    paths = evolution['files']
    actual = subprocess.check_output(
        ['git', 'diff', '--no-renames', '--name-status', baseline, commit, '--', prefix],
        cwd=repo, text=True).splitlines()
    parent = subprocess.check_output(['git', 'rev-parse', commit + '^'], cwd=repo, text=True).strip()
    if parent != baseline or set(actual) != {f'M\t{prefix}/{path}' for path in paths}:
        raise ValueError('Primary replacement source evolution differs from the fixed scope')
    before = committed_inputs(repo, baseline, prefix, sorted(paths))
    after = committed_inputs(repo, commit, prefix, sorted(paths))
    for name, digests in paths.items():
        if (hashlib.sha256(before[name]).hexdigest() != digests['before'] or
                hashlib.sha256(after[name]).hexdigest() != digests['after']):
            raise ValueError('Primary replacement source input differs: ' + name)
    # Unrecognized working-tree bytes still reach their original historical guards.
    return {name: data for name, data in before.items() if (source / name).is_file() and
            (overlay[name] if name in overlay else (source / name).read_bytes()) == after[name]}


def default_role_predecessors(source, repo, later_predecessors):
    """Reconstruct only exact CMI default-role candidate sources for the historical gates."""
    from check_directory_migration import committed_inputs

    revision = load_manifest('linux_default_role_replacement')
    closeout = load_manifest('linux_default_role_compatibility')
    has_fixtures = (source / 'test').is_dir()
    paths = revision['files'] | (revision['fixture'] if has_fixtures else {})
    successors = closeout['files'] | (closeout['fixture'] if has_fixtures else {})
    if closeout['baseline'] != revision['baseline'] or not closeout['files'].keys() <= revision['files'].keys():
        raise ValueError('Default role compatibility evolution has a different predecessor or source scope')
    for name, evolution in successors.items():
        if name not in paths and name.startswith('test/'):
            paths[name] = {'before': evolution['before'], 'after': evolution['before']}
        if evolution['before'] != paths[name]['after']:
            raise ValueError('Default role compatibility predecessor differs: ' + name)
    originals = committed_inputs(repo, revision['baseline'], revision['source_root'], sorted(paths))
    for name, data in originals.items():
        if hashlib.sha256(data).hexdigest() != paths[name]['before']:
            raise ValueError('Linux CMI default role predecessor differs: ' + name)
    return {name: data for name, data in originals.items() if (source / name).is_file() and
            hashlib.sha256(later_predecessors[name] if name in later_predecessors else
                           (source / name).read_bytes()).hexdigest() ==
            successors.get(name, paths[name])['after']}


def primary_priority_predecessors(source, repo, overlay):
    """Replay only the exact manual-priority candidate, leaving unrecognized bytes visible to frozen guards."""
    from check_directory_migration import committed_inputs

    evolution = load_manifest('linux_primary_manual_priority')
    paths = evolution['files']
    scope = {'infrastructure/assembly/exports/sim_service_module.h', 'infrastructure/assembly/sim_module.h',
             'infrastructure/assembly/sim_module_factory.cpp', 'infrastructure/assembly/sim_service_module.cpp',
             'role_assignment/assignment_requests.h', 'role_assignment/assignment_service.cpp',
             'role_assignment/assignment_service.h'}
    if set(paths) != scope:
        raise ValueError('Manual Primary priority source scope differs')
    baseline = committed_inputs(repo, evolution['baseline'], evolution['source_root'], sorted(paths))
    if any(hashlib.sha256(data).hexdigest() != paths[name]['before'] for name, data in baseline.items()):
        raise ValueError('Manual Primary priority predecessor differs')
    return {name: data for name, data in baseline.items() if (source / name).is_file() and
            hashlib.sha256(overlay.get(name, (source / name).read_bytes())).hexdigest() == paths[name]['after']}


def shared_library_predecessors(source, repo):
    """Replay changed historical inputs only after exact successor verification."""
    from check_directory_migration import committed_inputs

    revision = load_manifest('p6_2_t01_a')
    refresh = verified_primary_inputs(source, repo, load_manifest('linux_primary_refresh'), {})
    priority = refresh | primary_priority_predecessors(source, repo, refresh)
    primary = priority | primary_replacement_predecessors(source, repo, priority)
    if (source / 'test').is_dir():
        closure = load_manifest('linux_primary_closure')
        name = 'test/framework/internal/host/primary/primary_environment.h'
        if set(closure['fixture']) != {name}:
            raise ValueError('Linux Primary closure fixture evolution scope differs')
        digests = closure['fixture'][name]
        baseline_fixture = committed_inputs(repo, closure['baseline'], closure['source_root'], [name])[name]
        if hashlib.sha256(baseline_fixture).hexdigest() != digests['before']:
            raise ValueError('Linux Primary closure fixture predecessor differs: ' + name)
        if hashlib.sha256((source / name).read_bytes()).hexdigest() == digests['after']:
            primary[name] = baseline_fixture
    default_roles = default_role_predecessors(source, repo, primary)
    predecessors = primary | default_roles

    def current_bytes(name):
        return predecessors[name] if name in predecessors else (source / name).read_bytes()

    prefix = 'telephony_core_service/services/multisim'
    baseline, commit = revision['baseline'], revision['commit']
    changes = subprocess.check_output(
        ['git', 'diff', '--no-renames', '--name-status', baseline, commit, '--', prefix],
        cwd=repo, text=True).splitlines()
    approved = {f'{kind}\t{prefix}/{name}' for kind, group in
                (('M', revision['files']), ('A', revision['added'])) for name in group}
    if set(changes) != approved or subprocess.check_output(
            ['git', 'rev-parse', commit + '^'], cwd=repo, text=True).strip() != baseline:
        raise ValueError('SIM shared library evolution does not match the fixed production diff')
    after = revision['files'] | revision['added']
    committed = committed_inputs(repo, commit, prefix, sorted(after))
    successor = load_manifest('linux_ims_replacement')
    if set(successor['files']) != {'BUILD.gn', 'infrastructure/assembly/sim_service_module.cpp',
                                   'infrastructure/assembly/exports/sim_service_module.h'}:
        raise ValueError('Linux IMS replacement production evolution scope differs')
    successor_inputs = committed_inputs(repo, successor['baseline'], prefix, sorted(successor['files']))
    for name, digest in successor['files'].items():
        if hashlib.sha256(current_bytes(name)).hexdigest() != digest:
            raise ValueError('SIM shared library source input differs: ' + name)
    if any(committed.get(name) != data for name, data in successor_inputs.items()):
        raise ValueError('Linux IMS replacement predecessor does not match the accepted shared-library source')
    for name, digest in after.items():
        current = successor_inputs[name] if name in successor_inputs else current_bytes(name)
        if hashlib.sha256(committed[name]).hexdigest() != digest or current != committed[name]:
            raise ValueError('SIM shared library source input differs: ' + name)
    fixture_inputs = successor['fixture']
    if set(fixture_inputs) != {'test/framework/internal/host/primary/primary_environment.h'}:
        raise ValueError('Linux IMS replacement fixture evolution scope differs')
    lifecycle = load_manifest('linux_host_lifecycle')
    lifecycle_files = lifecycle['files']
    lifecycle_previous = committed_inputs(repo, lifecycle['baseline'], prefix, sorted(lifecycle_files))
    for name, digest in lifecycle['predecessor_files'].items():
        if hashlib.sha256(lifecycle_previous[name]).hexdigest() != digest:
            raise ValueError('Linux Host lifecycle production predecessor differs: ' + name)
    for name, digest in lifecycle_files.items():
        current = source / name
        if not current.is_file() or hashlib.sha256(current_bytes(name)).hexdigest() != digest:
            raise ValueError('Linux Host lifecycle production source differs: ' + name)
    lifecycle_inputs = lifecycle['fixture']
    if set(lifecycle_inputs) != set(fixture_inputs):
        raise ValueError('Linux Host lifecycle fixture evolution scope differs')
    lifecycle_predecessor = committed_inputs(repo, lifecycle['baseline'], prefix, sorted(lifecycle_inputs))
    for name, digest in fixture_inputs.items():
        if hashlib.sha256(lifecycle_predecessor[name]).hexdigest() != digest:
            raise ValueError('Linux Host lifecycle predecessor differs: ' + name)
    if (source / 'test').is_dir():
        for name, digest in fixture_inputs.items():
            current = (source / name)
            current_digest = hashlib.sha256(current_bytes(name)).hexdigest() if current.is_file() else None
            if current_digest not in {digest, lifecycle_inputs.get(name)}:
                raise ValueError('Linux IMS replacement fixture input differs: ' + name)
    before_fixture = committed_inputs(repo, successor['baseline'], prefix, sorted(fixture_inputs))
    return (predecessors | committed_inputs(repo, baseline, prefix, sorted(revision['files'])) |
            before_fixture | lifecycle_previous)


def migration_inputs(source, repo):
    from check_directory_migration import committed_inputs
    from comment_evolution import (design_comment_evolution, load_manifest as load_comment_manifest,
                                   validate_manifest, verify_current_source)

    m1 = load_manifest('af2_m1')
    m2 = load_manifest('af2_m2')
    m3 = load_manifest('af2_m3')
    wp02 = load_manifest('af2_m9_wp02_puk')
    imsi = load_manifest('af2_m9_d05_imsi')
    wp03 = load_manifest('af2_m9_wp03_imsi')
    wp05 = load_manifest('af2_m9_wp05')
    wp02_shared = set(wp02['files']) | set(imsi['files']) | set(wp03['files']) | set(wp05['files']) | {'BUILD.gn'}
    prefix = 'telephony_core_service/services/multisim'
    # Check live R1 or explicitly approved post-R1 remediation inputs before replaying
    # the frozen checks with the R1 predecessor blobs.
    r1 = load_manifest('semantic_naming_r1')
    remediation = load_manifest('target_cpp_coding_standard')
    naming_governance = load_manifest('multisim_naming_governance_20261204')
    comment_enrichment = load_comment_manifest(Path(__file__).parent)
    before_comment_enrichment, _ = validate_manifest(repo, comment_enrichment)
    design_comments, before_design_comments, after_design_comments = design_comment_evolution(repo)
    # Replay a predecessor only when the working-tree bytes exactly match the approved successor.
    # Leave unexpected inputs visible to the original migration guards.
    before_shared = shared_library_predecessors(source, repo)

    def pre_shared(name):
        return before_shared[name] if name in before_shared else (source / name).read_bytes()

    original_design_inputs = {
        name: before_design_comments[name] for name, approved in after_design_comments.items()
        if (source / name).is_file() and pre_shared(name) == approved
    }

    def pre_design_comments(name):
        return original_design_inputs[name] if name in original_design_inputs else pre_shared(name)

    for name, expected in r1['files'].items():
        current = hashlib.sha256(pre_design_comments(name)).hexdigest()
        approved_after_r1 = (
            (name in remediation['files'] and current == remediation['files'][name]) or
            (name in naming_governance['files'] and current == naming_governance['files'][name]) or
            (name in comment_enrichment['files'] and current == comment_enrichment['files'][name])
        )
        if current != expected and not approved_after_r1:
            raise ValueError('Semantic naming R1 source input differs: ' + name)
    before_governance = committed_inputs(
        repo, naming_governance['baseline'], prefix, sorted(naming_governance['files']))
    before_remediation = committed_inputs(
        repo, remediation['baseline'], prefix, sorted(remediation['files']))
    before_r1 = committed_inputs(repo, r1['baseline'], prefix, sorted(r1['files']))

    def pre_comment_enrichment(name):
        current = pre_design_comments(name)
        expected = comment_enrichment['files'].get(name)
        return before_comment_enrichment[name] if expected and hashlib.sha256(current).hexdigest() == expected else current

    def pre_governance(name):
        current = pre_comment_enrichment(name)
        expected = naming_governance['files'][name]
        return before_governance[name] if hashlib.sha256(current).hexdigest() == expected else current

    def current_before_governance(name):
        return pre_governance(name) if name in before_governance else pre_comment_enrichment(name)

    def pre_remediation(name):
        current = current_before_governance(name)
        expected = remediation['files'][name]
        return before_remediation[name] if hashlib.sha256(current).hexdigest() == expected else current

    def pre_r1(name):
        return before_r1[name] if name in before_r1 else (
            pre_remediation(name) if name in before_remediation else (
                pre_governance(name) if name in before_governance else pre_design_comments(name)))

    before_card_status = {
        name: pre_remediation(name) for name in before_remediation
    } | before_r1
    for manifest in ('p2_1_t01_t4_fix', 'p2_1_t01'):
        revision = load_manifest(manifest)
        for name, expected in revision['files'].items():
            contents = before_card_status[name] if name in before_card_status else current_before_governance(name)
            if hashlib.sha256(contents).hexdigest() != expected:
                raise ValueError(f'{manifest} Card status input differs: {name}')
        before_card_status.update(committed_inputs(repo, revision['baseline'], prefix, sorted(revision['files'])))
    upstream_sync = load_manifest('upstream_sync_20261202')
    for name, expected in upstream_sync['files'].items():
        if hashlib.sha256(pre_r1(name)).hexdigest() != expected:
            raise ValueError('Upstream slot-count compatibility input differs: ' + name)
    before_m9 = before_card_status | committed_inputs(repo, upstream_sync['baseline'], prefix, sorted(upstream_sync['files']))
    for manifest, stage in (
        ('af2_m9_ir_original_receipts', 'AF2 M9 Implementation Ready original receipts'),
        ('af2_m9_wp02_puk', 'AF2 M9 WP-02 PUK'),
        ('af2_m9_wp03_imsi', 'AF2 M9 WP-03 IMSI'),
        ('af2_m9_wp05', 'AF2 M9 WP-05 Unified Candidate'),
        ('af2_m9_d04_c1_completion_receipt', 'AF2 M9 D04 C1 completion receipt'),
        ('af2_m9_d04_close_receipts', 'AF2 M9 D04 close receipts'),
        ('af2_m9_d04_c1_recovery', 'AF2 M9 D04 C1 recovery'),
        ('af2_m9_d04_close_gate', 'AF2 M9 D04 close gates'),
        ('af2_m9_d04_close_observation', 'AF2 M9 D04 close observation'),
        ('af2_m9_d04_ef', 'AF2 M9 D04 EF'),
        ('af2_m9_d04_c1_round', 'AF2 M9 D04 C1 round'),
        ('af2_m9_d01_formal_c1', 'AF2 M9 D01 formal C1'),
        ('af2_m9_d01_c1_completion', 'AF2 M9 D01 C1 completion'),
        ('af2_m9_d01_c1_protocol', 'AF2 M9 D01 C1 protocol'),
        ('af2_m9_d01_c1_prewrite', 'AF2 M9 D01 C1 prewrite'),
        ('af2_m9_d01_c1_restore', 'AF2 M9 D01 C1 restore'),
        ('af2_m9_d01_formal_b', 'AF2 M9 D01 formal B'),
        ('af2_m9_d01_b_store', 'AF2 M9 D01 B Store'),
        ('af2_m9_d01_disposition', 'AF2 M9 D01 disposition'),
        ('af2_m9_d04_radio_evidence', 'AF2 M9 D04 Radio evidence'),
        ('af2_m9_d01_permission', 'AF2 M9 D01 permission'),
        ('af2_m9_d04_radio', 'AF2 M9 D04 Radio'),
        ('af2_m9_d03_pin', 'AF2 M9 D03 PIN'),
        ('af2_m9_d03_iccid', 'AF2 M9 D03 ICCID'),
        ('af2_m9_d02_transport', 'AF2 M9 D02 transport'),
        ('af2_m9_d02_admission', 'AF2 M9 D02 admission'),
        ('af2_m9_d01_routing', 'AF2 M9 D01 routing'),
        ('af2_m9_d01', 'AF2 M9 D01'),
        ('af2_m9', 'AF2 M9'),
    ):
        if manifest in ('af2_m9_wp02_puk', 'af2_m9_wp03_imsi'):
            continue
        revision = load_manifest(manifest)
        for name, expected in (revision['files'] | revision.get('added', {})).items():
            if manifest not in ('af2_m9_wp02_puk', 'af2_m9_wp03_imsi', 'af2_m9_wp05') and stage.startswith('AF2 M9') and name in wp02_shared:
                continue
            if manifest == 'af2_m9_wp05':
                contents = pre_r1(name)
            else:
                contents = before_m9[name] if name in before_m9 else current_before_governance(name)
            if hashlib.sha256(contents).hexdigest() != expected:
                raise ValueError(f'{stage} source input differs: {name}')
        before_m9.update(committed_inputs(repo, revision['baseline'], prefix, sorted(revision['files'])))

    def pre_m9(name):
        return before_m9[name] if name in before_m9 else current_before_governance(name)

    m8 = load_manifest('af2_m8')
    before_m8 = committed_inputs(repo, m8['baseline'], prefix, sorted(m8['files']))
    for name, expected in m8['files'].items():
        if hashlib.sha256(pre_m9(name)).hexdigest() != expected:
            raise ValueError('AF2 M8 source input differs: ' + name)

    def pre_m8(name):
        return before_m8[name] if name in before_m8 else pre_m9(name)

    m7b = load_manifest('af2_m7b')
    before_m7b = committed_inputs(repo, m7b['baseline'], prefix, sorted(m7b['files']))
    for name, expected in (m7b['files'] | m7b['added']).items():
        if hashlib.sha256(pre_m8(name)).hexdigest() != expected:
            raise ValueError('AF2 M7B source input differs: ' + name)

    def pre_m7b(name):
        return before_m7b[name] if name in before_m7b else pre_m8(name)

    m7a = load_manifest('af2_m7a')
    before_m7a = committed_inputs(repo, m7a['baseline'], prefix, sorted(m7a['files']))
    for name, expected in m7a['files'].items():
        if hashlib.sha256(pre_m7b(name)).hexdigest() != expected:
            raise ValueError('AF2 M7A source input differs: ' + name)

    def pre_m7a(name):
        return before_m7a[name] if name in before_m7a else pre_m7b(name)

    m6 = load_manifest('af2_m6')
    before_m6 = committed_inputs(repo, m6['baseline'], prefix, sorted(m6['files']))
    for name, expected in (m6['files'] | m6['added']).items():
        if hashlib.sha256(pre_m7a(name)).hexdigest() != expected:
            raise ValueError('AF2 M6 source input differs: ' + name)

    def pre_m6(name):
        return before_m6[name] if name in before_m6 else pre_m7a(name)

    m5 = load_manifest('af2_m5')
    before_m5 = committed_inputs(repo, m5['baseline'], prefix, sorted(m5['files']))
    for name, expected in m5['files'].items():
        if hashlib.sha256(pre_m6(name)).hexdigest() != expected:
            raise ValueError('AF2 M5 source input differs: ' + name)

    def pre_m5(name):
        return before_m5[name] if name in before_m5 else pre_m6(name)

    m4 = load_manifest('af2_m4')
    before_m4 = committed_inputs(repo, m4['baseline'], prefix, sorted(m4['files']))
    for name, expected in m4['files'].items():
        if hashlib.sha256(pre_m5(name)).hexdigest() != expected:
            raise ValueError('AF2 M4 source input differs: ' + name)

    def pre_m4(name):
        return before_m4[name] if name in before_m4 else pre_m5(name)

    before_m3 = committed_inputs(repo, m3['baseline'], prefix, sorted(m3['files']))
    for name, expected in (m3['files'] | m3['added']).items():
        if hashlib.sha256(pre_m4(name)).hexdigest() != expected:
            raise ValueError('AF2 M3 source input differs: ' + name)

    def pre_m3(name):
        return before_m3[name] if name in before_m3 else pre_m4(name)

    prior = m2['prior_layout_deltas']
    before_m2 = committed_inputs(repo, m2['baseline'], prefix, sorted(set(m2['files']) | set(prior)))
    for name, delta in prior.items():
        if not delta['reason'] or hashlib.sha256(before_m2[name]).hexdigest() != delta['sha256']:
            raise ValueError('Pre-M2 historical layout input differs: ' + name)
        if name not in m2['files'] and pre_m3(name) != before_m2[name]:
            raise ValueError('Active pre-M2 layout input differs: ' + name)
    for name, expected in (m2['files'] | m2['added']).items():
        if hashlib.sha256(pre_m3(name)).hexdigest() != expected:
            raise ValueError('AF2 M2 source input differs: ' + name)
    before_m1 = committed_inputs(repo, m1['baseline'], prefix, sorted(m1['files']))
    for name, expected in m1['files'].items():
        contents = before_m2[name] if name in before_m2 else pre_m3(name)
        if hashlib.sha256(contents).hexdigest() != expected:
            raise ValueError('AF2 M1 source input differs: ' + name)
    verify_current_source(source, comment_enrichment, before_shared | original_design_inputs)
    verify_current_source(source, design_comments, before_shared)
    role_files = load_manifest('linux_default_role_replacement')['files']
    role_inputs = {name: before_shared[name] for name in role_files if name in before_shared}
    return (role_inputs | before_m9 | before_m8 | before_m7b | before_m7a | before_m6 |
            before_m5 | before_m4 | before_m3 | before_m2 | before_m1)


def matches_prior_layout_delta(name, predecessor):
    # The historical input has already been checked against its original commit and digest.
    expected = load_manifest('af2_m2')['prior_layout_deltas'].get(name)
    return bool(expected and hashlib.sha256(predecessor).hexdigest() == expected['sha256'])
