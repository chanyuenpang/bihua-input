"""Real Rime measures the per-commit cost of the association store save paths.

Issue #4: with local association enabled, version 0.6.44 re-encoded the whole
learned snapshot and atomically rewrote the file on every committed character,
on the keystroke thread. Mainline stages an in-memory delta through the
bihua_store_async handshake instead; the native backend drains it to a
background writer. This benchmark seeds a full-capacity learned state in an
isolated user directory, commits characters through real Rime, and compares
per-commit timings: association off, the synchronous fallback path (what
0.6.44 always did), and the async delta path with emulated native draining.
"""
import argparse
import ctypes as c
import importlib.util
import json
from pathlib import Path
import shutil
import time
import uuid

spec = importlib.util.spec_from_file_location('rime_abi', Path(__file__).with_name('Test-Rime.py'))
abi = importlib.util.module_from_spec(spec)
spec.loader.exec_module(abi)

CHARS = '一二三四五六七八九十千百家国中平天上下里'
COMMIT_MS_BOUND = 30.0


def fnv(text):
    value = 2166136261
    for byte in text.encode('utf-8'):
        value = ((value ^ byte) * 16777619) & 0xffffffff
    return f'{value:08x}'


def seed_snapshot(path, window_events=1000, confirmed_phrases=300):
    window, segment, base = [], 1, 1700000000
    for index in range(window_events):
        window.append({'text': CHARS[index % len(CHARS)], 'segment': 1 + index // 5,
                       'sequence': index + 1, 'observed_at': base + index})
    confirmed = {}
    count = 0
    for first in CHARS:
        for second in CHARS:
            if count >= confirmed_phrases:
                break
            confirmed[first + second] = {'score': 10 + count % 11, 'positive_count': 1 + count % 5,
                                          'negative_count': 0, 'recent': 1 + count % window_events,
                                          'last_feedback_at': base + count, 'hidden_sequence': 0,
                                          'origin': 'personal'}
            count += 1
        if count >= confirmed_phrases:
            break
    payload = json.dumps({'version': 2, 'policy': 'shown_choice_v1', 'capacity': window_events,
                          'sequence': window_events, 'segment': 1 + (window_events - 1) // 5,
                          'window': window, 'confirmed': confirmed}, ensure_ascii=False,
                         separators=(',', ':'))
    envelope = json.dumps({'format': 1, 'revision': 7, 'payload': payload, 'checksum': fnv(payload)},
                         ensure_ascii=False, separators=(',', ':')) + '\n'
    path.write_text(envelope, encoding='utf-8')
    return len(window), len(confirmed), len(envelope)


def prepare(root, profile, user, association):
    schema = (root / 'rime/bihua_local.schema.yaml').read_text(encoding='utf-8')
    if association:
        schema = schema.replace('  personal_association: false', '  personal_association: true')
        schema = schema.replace('  static_association: false', '  static_association: true')
    (user / 'lua').mkdir(parents=True, exist_ok=True)
    for path in (root / 'rime/lua').glob('*.lua'):
        shutil.copy2(path, user / 'lua' / path.name)
    (user / 'bihua_local.schema.yaml').write_text(schema, encoding='utf-8')
    for name in ('bihua_local.dict.yaml', 'bihua_local.manifest.json', 'bihua_local_data.lua',
                 'bihua_local_associations.lua'):
        shutil.copy2(profile / name, user / name if name.endswith(('.yaml', '.json')) else user / 'lua' / name)
    (user / 'default.custom.yaml').write_text('patch:\n  schema_list:\n    - schema: bihua_local\n', encoding='utf-8')


def profile_store(user):
    # Timing counters for the async staging steps, reported through a property.
    path = user / 'lua' / 'bihua_association_store.lua'
    text = path.read_text(encoding='utf-8')
    old = """    local snapshot = owner.state:snapshot()
    local delta = Delta.between(owner.pending_snapshot, snapshot, owner.pending_revision)
    local bytes = Delta.encode(delta, window_json(owner, delta.window))
    if #bytes > 256 * 1024 then
      owner.read_only, owner.status = true, "learning_projection_too_large"
      return false, owner.status
    end
    context:set_property("bihua_store_delta", bytes)"""
    new = """    local p=_G.__perf or {} _G.__perf=p
    local t0=os.clock()
    local snapshot = owner.state:snapshot()
    local t1=os.clock()
    local delta = Delta.between(owner.pending_snapshot, snapshot, owner.pending_revision)
    local t2=os.clock()
    local bytes = Delta.encode(delta, window_json(owner, delta.window))
    local t3=os.clock()
    if #bytes > 256 * 1024 then
      owner.read_only, owner.status = true, "learning_projection_too_large"
      return false, owner.status
    end
    context:set_property("bihua_store_delta", bytes)
    local t4=os.clock()
    p.snapshot=(p.snapshot or 0)+(t1-t0) p.between=(p.between or 0)+(t2-t1)
    p.encode=(p.encode or 0)+(t3-t2) p.stage=(p.stage or 0)+(t4-t3)
    p.saves=(p.saves or 0)+1
    context:set_property("bihua_store_profile",Json.encode(p))"""
    assert old in text
    path.write_text(text.replace(old, new), encoding='utf-8')


def profile_runtime(user):
    # Timing counters for prediction generation inside the update notifier.
    path = user / 'lua' / 'bihua_association_runtime.lua'
    text = path.read_text(encoding='utf-8')
    old = """    env.association_rows = env.association:query(env.prediction_limit, env.static_associations and env.static_associations[previous])"""
    new = """    local t0=os.clock()
    env.association_rows = env.association:query(env.prediction_limit, env.static_associations and env.static_associations[previous])
    local p=_G.__perf or {} _G.__perf=p p.query=(p.query or 0)+(os.clock()-t0)
    p.queries=(p.queries or 0)+1
    ctx:set_property("bihua_runtime_profile",Json.encode(p))"""
    assert old in text
    text = text.replace(old, new)
    old_import = 'local Core = require("bihua_association_core")'
    assert old_import in text
    text = text.replace(old_import, old_import + '\nlocal Json = require("bihua_json")')
    path.write_text(text, encoding='utf-8')


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('--dll', required=True)
    parser.add_argument('--shared', required=True)
    parser.add_argument('--profile', type=Path, required=True)
    parser.add_argument('--commits', type=int, default=40)
    parser.add_argument('--window', type=int, default=1000)
    parser.add_argument('--relations', type=int, default=300)
    parser.add_argument('--instrument', action='store_true')
    args = parser.parse_args()
    root = Path(__file__).resolve().parent.parent
    user = root / '.verification' / ('association-perf-' + uuid.uuid4().hex)
    if not user.is_relative_to((root / '.verification').resolve()):
        raise ValueError('Test user directory must be private')
    user.mkdir(parents=True, exist_ok=True)
    events, relations, seed_bytes = seed_snapshot(user / 'bihua_personal_association_v1.jsonl',
                                                  args.window, args.relations)
    prepare(root, args.profile, user, association=True)
    if args.instrument:
        profile_store(user)
        profile_runtime(user)

    dll = c.CDLL(str(Path(args.dll).resolve()))
    bind = lambda name, restype, *types: (lambda fn: (setattr(fn, 'restype', restype), setattr(fn, 'argtypes', list(types)), fn)[-1])(getattr(dll, name))
    setup = bind('RimeSetup', None, c.POINTER(abi.Traits))
    initialize = bind('RimeInitialize', None, c.POINTER(abi.Traits))
    finalize = bind('RimeFinalize', None)
    maintenance = bind('RimeStartMaintenance', c.c_int, c.c_int)
    join = bind('RimeJoinMaintenanceThread', None)
    create = bind('RimeCreateSession', c.c_size_t)
    destroy = bind('RimeDestroySession', c.c_int, c.c_size_t)
    select = bind('RimeSelectSchema', c.c_int, c.c_size_t, c.c_char_p)
    process = bind('RimeProcessKey', c.c_int, c.c_size_t, c.c_int, c.c_int)
    context = bind('RimeGetContext', c.c_int, c.c_size_t, c.POINTER(abi.Context))
    free_context = bind('RimeFreeContext', c.c_int, c.POINTER(abi.Context))
    clear = bind('RimeClearComposition', None, c.c_size_t)
    get_commit = bind('RimeGetCommit', c.c_int, c.c_size_t, c.POINTER(abi.Commit))
    free_commit = bind('RimeFreeCommit', c.c_int, c.POINTER(abi.Commit))
    get_property = bind('RimeGetProperty', c.c_int, c.c_size_t, c.c_char_p, c.c_char_p, c.c_size_t)
    set_property = bind('RimeSetProperty', None, c.c_size_t, c.c_char_p, c.c_char_p)

    traits = abi.initialized(abi.Traits)
    traits.shared_data_dir = str(Path(args.shared).resolve()).encode()
    traits.user_data_dir = str(user).encode()
    traits.app_name = b'rime.bihua_local_test'
    traits.log_dir = b''
    traits.min_log_level = 2
    setup(c.byref(traits))
    initialize(c.byref(traits))
    maintenance(1)
    join()
    session = create()
    assert session and select(session, b'bihua_local'), 'Cannot select local schema'
    result = {'sandbox': str(user), 'seeded_window_events': events, 'seeded_relations': relations,
              'seed_bytes': seed_bytes, 'commits': args.commits}

    def key(k, *rest):
        return process(session, ord(k) if isinstance(k, str) else k, sum(rest))

    def property(name):
        buffer = c.create_string_buffer(512 * 1024)
        assert get_property(session, name.encode(), buffer, len(buffer)) or not buffer.value
        return buffer.value.decode('utf-8')

    def candidates():
        ctx = abi.initialized(abi.Context)
        assert context(session, c.byref(ctx))
        try:
            return [abi.text(ctx.menu.candidates[i].text) for i in range(ctx.menu.num_candidates)]
        finally:
            free_context(c.byref(ctx))

    def read_commit():
        out = abi.initialized(abi.Commit)
        if not get_commit(session, c.byref(out)):
            return ''
        try:
            return abi.text(out.text)
        finally:
            free_commit(c.byref(out))

    def drain_delta():
        delta = property('bihua_store_delta')
        if delta:
            set_property(session, b'bihua_store_delta', b'')
        return delta

    def type_ones(async_mode):
        commits, deltas = [], []
        for _ in range(args.commits):
            clear(session)
            key('h')
            index = candidates().index('一')
            started = time.perf_counter()
            key(str(index + 1))
            commits.append((time.perf_counter() - started) * 1000)
            assert read_commit() == '一'
            if async_mode:
                deltas.append(drain_delta())
        return commits, deltas

    # Association off: same typing with the runtime never initialized.
    clear(session)
    set_property(session, b'bihua_runtime_settings',
                 json.dumps({'revision': 1, 'association': False, 'pages': 1}, separators=(',', ':')).encode())
    off = []
    for _ in range(args.commits):
        clear(session)
        started = time.perf_counter()
        key('h')
        off.append((time.perf_counter() - started) * 1000)
        assert candidates() and candidates()[0] == '一'
        key('1')
        assert read_commit() == '一'
    result['association_off_mean_ms'] = round(sum(off) / len(off), 3)

    sync, _ = type_ones(False)
    result['association_sync'] = {'mean_ms': round(sum(sync) / len(sync), 3), 'max_ms': round(max(sync), 3)}
    assert property('bihua_personal_storage_status') == 'ok', property('bihua_personal_storage_status')

    set_property(session, b'bihua_store_async', b'1')
    async_commits, deltas = type_ones(True)
    result['association_async'] = {'mean_ms': round(sum(async_commits) / len(async_commits), 3),
                                   'max_ms': round(max(async_commits), 3),
                                   'staged_deltas': len(deltas), 'delta_bytes_mean': round(sum(map(len, deltas)) / len(deltas))}
    assert all(len(size) > 0 for size in deltas), 'Async path stopped staging deltas'
    revision = None
    for delta in deltas:
        parsed = json.loads(delta)
        assert parsed['format'] == 1 and parsed['version'] == 2, parsed['format']
        assert len(parsed['window']) == args.window
        assert parsed['base_revision'] == parsed['revision'] - 1
        if revision is not None:
            assert parsed['base_revision'] == revision + 1, 'Delta revision chain skipped'
        revision = parsed['base_revision']
        previous = None
        for event in parsed['window']:
            assert previous is None or event['sequence'] == previous + 1, 'Window sequence order broke'
            previous = event['sequence']
        assert parsed['window'][-1]['text'] == '一', parsed['window'][-1]
    status = property('bihua_personal_storage_status')
    assert status == 'pending', status
    if args.instrument:
        for name in ('bihua_store_profile', 'bihua_runtime_profile'):
            text = property(name)
            if text:
                result[name] = json.loads(text)
    set_property(session, b'bihua_store_async', b'')
    drain_delta()

    assert result['association_async']['mean_ms'] * 2 <= result['association_sync']['mean_ms'], result
    assert result['association_async']['mean_ms'] < COMMIT_MS_BOUND, result
    assert result['association_sync']['mean_ms'] > result['association_off_mean_ms'], result
    result['result'] = 'PASS'
    destroy(session)
    finalize()
    print(json.dumps(result, ensure_ascii=False, indent=2))


if __name__ == '__main__':
    main()