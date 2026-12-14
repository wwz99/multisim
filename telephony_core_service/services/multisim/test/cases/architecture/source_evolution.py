"""Verify active AF-2 inputs and replay the frozen layout comparisons."""
import hashlib
import json
from pathlib import Path


def load_manifest(name):
    return json.loads(Path(__file__).with_name(name + '_source_evolution.json').read_text())


def p1_1_t01_t3_targets():
    return set(load_manifest('p1_1_t01_t3_20261207')['files'])


def source_additions():
    return {name for stage in ('af2_m6', 'af2_m7b', 'af2_m9_d02_transport', 'af2_m9_d03_iccid', 'af2_m9_d03_pin',
                               'af2_m9_d04_ef')
            for name in load_manifest(stage)['added']}


def migration_inputs(source, repo):
    from check_directory_migration import committed_inputs
    from comment_evolution import load_manifest as load_comment_manifest, validate_manifest, verify_current_source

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
    p1_1_t01_t3 = load_manifest('p1_1_t01_t3_20261207')
    before_comment_enrichment, _ = validate_manifest(repo, comment_enrichment)
    for name, expected in r1['files'].items():
        current = hashlib.sha256((source / name).read_bytes()).hexdigest()
        approved_after_r1 = (
            (name in remediation['files'] and current == remediation['files'][name]) or
            (name in naming_governance['files'] and current == naming_governance['files'][name]) or
            (name in comment_enrichment['files'] and current == comment_enrichment['files'][name]) or
            (name in p1_1_t01_t3['files'] and current == p1_1_t01_t3['files'][name])
        )
        if current != expected and not approved_after_r1:
            raise ValueError('Semantic naming R1 source input differs: ' + name)
    before_governance = committed_inputs(
        repo, naming_governance['baseline'], prefix, sorted(naming_governance['files']))
    before_remediation = committed_inputs(
        repo, remediation['baseline'], prefix, sorted(remediation['files']))
    before_r1 = committed_inputs(repo, r1['baseline'], prefix, sorted(r1['files']))

    def pre_comment_enrichment(name):
        current = pre_t3(name)
        expected = comment_enrichment['files'].get(name)
        return before_comment_enrichment[name] if expected and hashlib.sha256(current).hexdigest() == expected else current

    def pre_governance(name):
        current = pre_comment_enrichment(name)
        expected = naming_governance['files'][name]
        return before_governance[name] if hashlib.sha256(current).hexdigest() == expected else current

    p1_1_t01_t3_before = committed_inputs(repo, p1_1_t01_t3['baseline'], prefix, sorted(p1_1_t01_t3['files']))

    def pre_t3(name):
        current = (source / name).read_bytes()
        expected = p1_1_t01_t3['files'].get(name)
        return p1_1_t01_t3_before[name] if expected and hashlib.sha256(current).hexdigest() == expected else current

    def current_before_governance(name):
        return pre_governance(name) if name in before_governance else pre_comment_enrichment(name)

    def pre_remediation(name):
        current = current_before_governance(name)
        expected = remediation['files'][name]
        return before_remediation[name] if hashlib.sha256(current).hexdigest() == expected else current

    def pre_r1(name):
        return before_r1[name] if name in before_r1 else (
            pre_remediation(name) if name in before_remediation else (
                pre_governance(name) if name in before_governance else pre_t3(name)))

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
    t3_test_files = p1_1_t01_t3.get('test_files', {})
    verify_current_source(source, comment_enrichment, set(p1_1_t01_t3['files']) | set(t3_test_files))
    for name, expected in p1_1_t01_t3['files'].items():
        if hashlib.sha256((source / name).read_bytes()).hexdigest() != expected:
            raise ValueError('P1.1 T01 T3 approved source input differs: ' + name)
    for name, expected in t3_test_files.items():
        path = source / name
        if path.exists() and hashlib.sha256(path.read_bytes()).hexdigest() != expected:
            raise ValueError('P1.1 T01 T3 approved test input differs: ' + name)
    return before_m9 | before_m8 | before_m7b | before_m7a | before_m6 | before_m5 | before_m4 | before_m3 | before_m2 | before_m1


def matches_prior_layout_delta(name, predecessor):
    # The historical input has already been checked against its original commit and digest.
    expected = load_manifest('af2_m2')['prior_layout_deltas'].get(name)
    return bool(expected and hashlib.sha256(predecessor).hexdigest() == expected['sha256'])
