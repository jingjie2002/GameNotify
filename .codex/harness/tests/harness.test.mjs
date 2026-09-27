import test from 'node:test';
import assert from 'node:assert/strict';
import fs from 'node:fs';
import os from 'node:os';
import path from 'node:path';
import { spawnSync } from 'node:child_process';
import { ROOT, atomicJson, hash, key, lock, modelProfile, readJson, runtime, safePath, settings } from '../core.mjs';
import { bindTask, checkpoint, getTask, inspectTask, listTasks, sessionPath, startTask, taskPath } from '../tasks.mjs';
import { handleHook, gitSnapshot, parseGitStatus } from '../hook.mjs';
import { discover } from '../discover.mjs';
import { install, planInstall } from '../install.mjs';

process.env.HARNESS_TEST = '1';
function fixture(t) {
  const base = fs.realpathSync(os.tmpdir());
  const root = fs.mkdtempSync(path.join(base, 'codex-harness-test-'));
  t.after(() => {
    const resolved = fs.realpathSync(root);
    if (path.dirname(resolved) !== base || !path.basename(resolved).startsWith('codex-harness-test-') || fs.lstatSync(root).isSymbolicLink()) throw Error('Unsafe test cleanup target');
    fs.rmSync(resolved, { recursive: true, force: true });
  });
  return root;
}
function put(root, relative, contents) {
  const f = safePath(root, relative); fs.mkdirSync(path.dirname(f), { recursive: true }); fs.writeFileSync(f, contents); return f;
}
const initial = { title: '跨批次任务', kind: 'learning', goal: '完成本课练习', acceptance: ['用户独立完成并核对结果'], batch: '讲清示例', next: '解释示例', remaining: ['独立练习'] };
const saved = { expectedRevision: 1, status: 'paused', summary: '已讲解，等待用户练习', next: '请用户回答', verified: ['已核对示例输出'], unverified: [], remaining: ['用户独立练习'], artifacts: [] };
const payload = (event, extra = {}) => ({ session_id: 'session-a', hook_event_name: event, model: 'gpt-6-astra', turn_id: 'turn-a', ...extra });
function begin(root, session = 'session-a', turn = 'turn-a') {
  handleHook(root, 'SessionStart', payload('SessionStart', { session_id: session }));
  handleHook(root, 'UserPromptSubmit', payload('UserPromptSubmit', { session_id: session, turn_id: turn }));
  return startTask(root, initial, session).task;
}
function allText(root) {
  let contents = '';
  for (const entry of fs.readdirSync(root, { withFileTypes: true })) {
    const full = path.join(root, entry.name);
    if (entry.isDirectory()) contents += allText(full);
    else if (entry.isFile()) contents += fs.readFileSync(full, 'utf8');
  }
  return contents;
}
function bundle(root) {
  const manifest = readJson(ROOT, '.codex/harness/manifest.json');
  for (const file of [...Object.keys(manifest.files), '.codex/harness/manifest.json']) put(root, file, fs.readFileSync(safePath(ROOT, file)));
}

test('managed paths reject traversal, absolute paths, ADS and sibling prefix escape', t => {
  const root = fixture(t);
  for (const p of ['../outside', '..\\outside', 'file:stream', path.resolve(root, '../sibling')]) assert.throws(() => safePath(root, p));
  assert.equal(safePath(root, 'data/file.json'), path.join(root, 'data/file.json'));
});
test('managed paths reject junctions/symlinks before reading or writing', t => {
  const root = fixture(t), destination = fixture(t);
  fs.symlinkSync(destination, path.join(root, 'linked'), process.platform === 'win32' ? 'junction' : 'dir');
  assert.throws(() => put(root, 'linked/file.json', '{}'), /链接/);
  assert.deepEqual(fs.readdirSync(destination), []);
});
test('corrupt JSON stays byte-identical after a failed checkpoint', t => {
  const root = fixture(t), id = 'task-broken'; put(root, taskPath(id), '{broken');
  assert.throws(() => checkpoint(root, id, saved), /损坏/);
  assert.equal(fs.readFileSync(safePath(root, taskPath(id)), 'utf8'), '{broken');
});
test('BOM input works and malformed task structure is rejected', t => {
  const root = fixture(t); put(root, 'input.json', '\uFEFF{"ok":true}');
  assert.deepEqual(readJson(root, 'input.json'), { ok: true });
  atomicJson(root, taskPath('wrong'), { id: 'other' });
  assert.throws(() => getTask(root, 'wrong'), /结构损坏/);
});
test('revision conflict cannot overwrite a newer checkpoint', t => {
  const root = fixture(t), task = startTask(root, initial).task;
  checkpoint(root, task.id, saved);
  assert.throws(() => checkpoint(root, task.id, saved), /版本冲突/);
  assert.equal(getTask(root, task.id).revision, 2);
});
test('completion requires evidence with no remaining or unverified acceptance items', t => {
  const root = fixture(t), task = startTask(root, initial).task;
  for (const data of [{ verified: [] }, { unverified: ['未运行'] }, { remaining: ['未完成'] }])
    assert.throws(() => checkpoint(root, task.id, { ...saved, status: 'completed', remaining: [], ...data }), /整体完成/);
  assert.equal(checkpoint(root, task.id, { ...saved, status: 'completed', remaining: [] }).status, 'completed');
});
test('blocked status requires a real recorded blocker and artifacts must exist', t => {
  const root = fixture(t), task = startTask(root, initial).task;
  assert.throws(() => checkpoint(root, task.id, { ...saved, status: 'blocked' }), /阻塞原因/);
  assert.throws(() => checkpoint(root, task.id, { ...saved, artifacts: ['missing.pptx'] }), /成果不存在/);
});
test('canonical progress changes and removed artifacts are reported', t => {
  const root = fixture(t); put(root, 'course/state.md', 'Lesson 1'); put(root, 'work.md', 'work');
  const task = startTask(root, { ...initial, progressRef: 'course/state.md' }).task;
  checkpoint(root, task.id, { ...saved, artifacts: ['work.md'] });
  put(root, 'course/state.md', 'Lesson 2'); fs.unlinkSync(safePath(root, 'work.md'));
  assert.equal(inspectTask(root, task.id).warnings.length, 2);
});
test('task history retains five previous versions and leaves external history alone', t => {
  const root = fixture(t); put(root, 'history.md', 'keep'); const task = startTask(root, initial).task;
  for (let rev = 1; rev <= 9; rev++) checkpoint(root, task.id, { ...saved, expectedRevision: rev });
  assert.equal(fs.readdirSync(safePath(root, runtime(`history/${task.id}`))).length, 5);
  assert.equal(fs.readFileSync(path.join(root, 'history.md'), 'utf8'), 'keep');
});
test('locking refuses concurrent updates without breaking an existing lock', t => {
  const root = fixture(t);
  lock(root, 'same', () => assert.throws(() => lock(root, 'same', () => {}), /记录正在更新/));
  assert.equal(lock(root, 'same', () => 42), 42);
});
test('model profiles match GPT-6, GPT-5.6 variants and unknown fallback', () => {
  for (const m of ['gpt-6', 'gpt-6-astra']) assert.equal(modelProfile(m).family, 'gpt-6');
  for (const m of ['gpt-5.6', 'gpt-5.6-sol', 'gpt-5.6-terra', 'gpt-5.6-luna']) assert.equal(modelProfile(m).family, 'gpt-5.6');
  for (const m of [null, '', 'gpt-60', 'custom']) assert.equal(modelProfile(m).family, 'generic');
});
test('configuration falls back safely for out of range values', t => {
  const root = fixture(t); atomicJson(root, '.codex/harness/settings.json', { contextChars: 999999, snapshotSlots: -1, stopPolicy: 'always' });
  assert.equal(settings(root).contextChars, 2200); assert.equal(settings(root).snapshotSlots, 5); assert.equal(settings(root).stopPolicy, 'remind');
});
test('startup context is bounded and exposes a session ID plus candidates', t => {
  const root = fixture(t); for (let i = 0; i < 15; i++) startTask(root, { ...initial, title: `任务 ${i} ${'长'.repeat(80)}` });
  const result = handleHook(root, 'SessionStart', payload('SessionStart'));
  const context = result.hookSpecificOutput.additionalContext;
  assert.ok(context.length <= 2200); assert.match(context, /session-a/); assert.ok((context.match(/"id":/g) || []).length <= 8);
});
test('model switching changes hints without resetting task state', t => {
  const root = fixture(t), task = begin(root);
  const result = handleHook(root, 'UserPromptSubmit', payload('UserPromptSubmit', { model: 'gpt-5.6-sol', turn_id: 'next' }));
  assert.match(result.hookSpecificOutput.additionalContext, /教学/);
  assert.equal(getTask(root, task.id).goal, initial.goal);
});
test('ordinary side questions clear this-turn binding and skip old task Stop checks', t => {
  const root = fixture(t); begin(root);
  handleHook(root, 'UserPromptSubmit', payload('UserPromptSubmit', { turn_id: 'side' }));
  assert.deepEqual(handleHook(root, 'Stop', payload('Stop', { turn_id: 'side' })), {});
  assert.ok(readJson(root, sessionPath('session-a')).taskId);
});
test('default Stop warns but never requests an extra model turn', t => {
  const root = fixture(t); begin(root);
  const result = handleHook(root, 'Stop', payload('Stop'));
  assert.ok(result.systemMessage); assert.equal(result.decision, undefined);
  assert.deepEqual(handleHook(root, 'Stop', payload('Stop')), {});
});
test('optional require-once requests only one checkpoint continuation', t => {
  const root = fixture(t); atomicJson(root, '.codex/harness/settings.json', { stopPolicy: 'require-once' }); begin(root);
  assert.equal(handleHook(root, 'Stop', payload('Stop')).decision, 'block');
  assert.equal(handleHook(root, 'Stop', payload('Stop')).decision, undefined);
});
test('stop_hook_active prevents checkpoint continuation loops', t => {
  const root = fixture(t); atomicJson(root, '.codex/harness/settings.json', { stopPolicy: 'require-once' }); begin(root);
  assert.equal(handleHook(root, 'Stop', payload('Stop', { stop_hook_active: true })).decision, undefined);
});
test('fresh checkpoint passes Stop and check report does not claim business tests', t => {
  const root = fixture(t), task = begin(root); checkpoint(root, task.id, saved);
  assert.deepEqual(handleHook(root, 'Stop', payload('Stop')), {});
  const result = readJson(root, runtime(`checks/${key('session-a')}-${key('turn-a')}.json`));
  assert.equal(result.businessTestsRun, false);
});
test('sessions keep independent bindings and snapshot rings', t => {
  const root = fixture(t), a = begin(root), b = begin(root, 'session-b', 'turn-b');
  for (let i = 0; i < 9; i++) handleHook(root, 'Interrupt', payload('Interrupt'));
  handleHook(root, 'SessionEnd', payload('SessionEnd', { session_id: 'session-b' }));
  assert.equal(readJson(root, sessionPath('session-a')).taskId, a.id);
  assert.equal(readJson(root, sessionPath('session-b')).taskId, b.id);
  const dir = safePath(root, runtime(`snapshots/${key('session-a')}`));
  assert.equal(fs.readdirSync(dir).filter(n => /^\d+\.json$/.test(n)).length, 5);
  const snapshot = readJson(root, runtime(`snapshots/${key('session-a')}/0.json`));
  assert.equal(snapshot.task.checkpointAt, null); assert.equal(snapshot.git, undefined);
});
test('prompt, tool output and transcript secrets are never copied into runtime', t => {
  const root = fixture(t); begin(root);
  const transcript = put(root, 'secret-transcript.txt', 'TRANSCRIPT_SECRET');
  handleHook(root, 'UserPromptSubmit', payload('UserPromptSubmit', { prompt: 'PROMPT_SECRET' }));
  bindTask(root, listTasks(root)[0].id, 'session-a');
  handleHook(root, 'PostToolUse', payload('PostToolUse', { tool_name: 'Bash', tool_input: { command: 'COMMAND_SECRET' }, tool_response: 'OUTPUT_SECRET', transcript_path: transcript }));
  handleHook(root, 'PreCompact', payload('PreCompact', { transcript_path: transcript }));
  assert.doesNotMatch(allText(safePath(root, runtime('.'))), /TRANSCRIPT_SECRET|PROMPT_SECRET|COMMAND_SECRET|OUTPUT_SECRET/);
});
test('guard is advisory, fires once per turn and leaves ordinary operations alone', t => {
  const root = fixture(t);
  assert.deepEqual(handleHook(root, 'PreToolUse', payload('PreToolUse', { tool_input: { command: 'git status' } })), {});
  const result = handleHook(root, 'PreToolUse', payload('PreToolUse', { tool_input: { command: 'git reset --hard' } }));
  assert.ok(result.hookSpecificOutput.additionalContext); assert.equal(result.decision, undefined);
  assert.deepEqual(handleHook(root, 'PreToolUse', payload('PreToolUse', { tool_input: { command: 'git reset --hard' } })), {});
});
test('guard detects root .env edits and exempts example files', t => {
  const root = fixture(t);
  for (const f of ['.env.example', '.env.sample', '.env.template']) assert.deepEqual(handleHook(root, 'PreToolUse', payload('PreToolUse', { tool_input: { command: `*** Update File: ${f}\n` } })), {});
  assert.ok(handleHook(root, 'PreToolUse', payload('PreToolUse', { tool_input: { command: '*** Update File: .env\n' } })).hookSpecificOutput);
});
test('git porcelain parser preserves first leading space, Unicode and rename source', () => {
  assert.deepEqual(parseGitStatus(' M 首个 文件.cpp\0R  新名字.cpp\0旧名字.cpp\0?? other\0'), [
    { status: ' M', path: '首个 文件.cpp' }, { status: 'R ', path: '新名字.cpp', from: '旧名字.cpp' }, { status: '??', path: 'other' }
  ]);
});
test('non-Git and parent Git do not masquerade as this workspace clean status', t => {
  const root = fixture(t); assert.equal(gitSnapshot(root).available, false);
  const git = spawnSync('git', ['init', root], { encoding: 'utf8', windowsHide: true }); assert.equal(git.status, 0, git.stderr);
  const child = path.join(root, 'child'); fs.mkdirSync(child);
  assert.equal(gitSnapshot(child).available, false);
  put(root, 'new.txt', 'new'); assert.equal(gitSnapshot(root).available, true); assert.ok(gitSnapshot(root).totalEntries > 0);
});
test('discovery is bounded, inventories tutorial code without classifying, skips caches', t => {
  const root = fixture(t); put(root, 'tutorial/example/package.json', '{"name":"tutorial"}');
  put(root, '.boss-browser-profile/private/package.json', '{}'); put(root, 'node_modules/private/package.json', '{}');
  put(root, '.codex/context/current-status.md', 'PRIVATE HISTORY '.repeat(90000));
  for (let i = 0; i < 90; i++) fs.mkdirSync(path.join(root, `dir${i}`));
  const result = discover(root); assert.ok(result.visitedDirectories <= 80);
  const text = JSON.stringify(result); assert.doesNotMatch(text, /PRIVATE HISTORY|browser-profile\/private|node_modules\/private/);
  assert.equal(result.kind, undefined); assert.ok(result.states[0].bytes > 1048576);
});
test('installer dry run performs zero target writes and empty install is idempotent', t => {
  const target = fixture(t); const plan = install(ROOT, target);
  assert.ok(plan.operations.length); assert.deepEqual(fs.readdirSync(target), []);
  const result = install(ROOT, target, true); assert.ok(result.changed > 0);
  assert.equal(install(ROOT, target, true).changed, 0);
});
test('custom config conflict stops before any target file changes', t => {
  const target = fixture(t); put(target, '.codex/config.toml', 'model = "custom"\n');
  assert.ok(planInstall(ROOT, target).conflicts.includes('.codex/config.toml'));
  assert.throws(() => install(ROOT, target, true), /尚未写入/);
  assert.equal(allText(target), 'model = "custom"\n');
  assert.equal(fs.existsSync(path.join(target, 'AGENTS.md')), false);
});
test('known previous managed files are backed up while business files and custom skills survive', t => {
  const target = fixture(t); bundle(target);
  const old = 'old managed rule'; put(target, 'AGENTS.md', old);
  const manifest = readJson(target, '.codex/harness/manifest.json'); manifest.version = '2.9.0'; manifest.files['AGENTS.md'] = hash(old);
  atomicJson(target, '.codex/harness/manifest.json', manifest);
  put(target, 'course/progress.md', 'keep progress'); put(target, '.agents/skills/teach/SKILL.md', 'keep custom');
  const result = install(ROOT, target, true);
  assert.equal(fs.readFileSync(safePath(target, `${result.backup}/files/AGENTS.md`), 'utf8'), old);
  assert.equal(fs.readFileSync(path.join(target, 'course/progress.md'), 'utf8'), 'keep progress');
  assert.equal(fs.readFileSync(path.join(target, '.agents/skills/teach/SKILL.md'), 'utf8'), 'keep custom');
});
test('source drift is detected before installing', t => {
  const source = fixture(t), target = fixture(t); bundle(source); put(source, 'AGENTS.md', 'tampered');
  assert.throws(() => install(source, target, true), /发行文件已变化/); assert.deepEqual(fs.readdirSync(target), []);
});
test('an interrupted migration rolls back replaced files and retains verified backups', t => {
  const target = fixture(t); bundle(target);
  const oldConfig = '[features]\nhooks = false\n', oldHooks = '{"hooks":{}}\n';
  put(target, '.codex/config.toml', oldConfig); put(target, '.codex/hooks.json', oldHooks);
  const previous = readJson(target, '.codex/harness/manifest.json');
  previous.files['.codex/config.toml'] = hash(oldConfig); previous.files['.codex/hooks.json'] = hash(oldHooks);
  atomicJson(target, '.codex/harness/manifest.json', previous);
  const originalRename = fs.renameSync; let injected = false;
  fs.renameSync = (from, to) => {
    if (!injected && to === safePath(target, '.codex/hooks.json')) { injected = true; throw Error('simulated disk failure'); }
    return originalRename(from, to);
  };
  try { assert.throws(() => install(ROOT, target, true), /已回滚/); }
  finally { fs.renameSync = originalRename; }
  assert.equal(injected, true);
  assert.equal(fs.readFileSync(safePath(target, '.codex/config.toml'), 'utf8'), oldConfig);
  assert.equal(fs.readFileSync(safePath(target, '.codex/hooks.json'), 'utf8'), oldHooks);
  const name = fs.readdirSync(safePath(target, '.codex/harness-backups'))[0];
  const transaction = readJson(target, `.codex/harness-backups/${name}/transaction.json`);
  assert.equal(transaction.status, 'failed'); assert.deepEqual(transaction.unrestored, []);
  assert.equal(fs.readFileSync(safePath(target, `.codex/harness-backups/${name}/files/.codex/config.toml`), 'utf8'), oldConfig);
});
test('target links and volume root are rejected', t => {
  const root = fixture(t), destination = fixture(t); const linked = path.join(root, 'linked');
  fs.symlinkSync(destination, linked, process.platform === 'win32' ? 'junction' : 'dir');
  assert.throws(() => planInstall(ROOT, linked), /链接/);
  assert.throws(() => planInstall(ROOT, path.parse(root).root), /根目录/);
});
test('actual configured bootstrap works from a nested Chinese spaced directory without Git', t => {
  const root = fixture(t); bundle(root); const nested = path.join(root, '中文 路径', 'child'); fs.mkdirSync(nested, { recursive: true });
  const hooks = readJson(root, '.codex/hooks.json').hooks;
  for (const event of Object.keys(hooks)) {
    const def = hooks[event][0].hooks[0]; const command = process.platform === 'win32' ? def.commandWindows : def.command;
    const result = spawnSync(command, { cwd: nested, input: JSON.stringify(payload(event)), shell: true, encoding: 'utf8', timeout: 5000, windowsHide: true });
    assert.equal(result.status, 0, `${event}: ${result.stderr}`); const output = JSON.parse(result.stdout); assert.equal(typeof output, 'object');
    if (event === 'SessionStart') assert.match(output.hookSpecificOutput.additionalContext, /session-a/);
    if (['Interrupt', 'SessionEnd'].includes(event)) assert.ok(def.timeout <= 3);
  }
  const receipt = readJson(root, runtime(`receipts/${key('session-a')}-SessionStart.json`)); assert.equal(receipt.origin, 'test');
});
test('hook loader emits valid advisory JSON on corrupt input and missing root', t => {
  const root = fixture(t); bundle(root);
  const command = readJson(root, '.codex/hooks.json').hooks.Stop[0].hooks[0].command;
  const invalid = spawnSync(command, { cwd: root, input: '{broken', shell: true, encoding: 'utf8', timeout: 5000, windowsHide: true });
  assert.equal(invalid.status, 0); assert.ok(JSON.parse(invalid.stdout).systemMessage);
  const empty = fixture(t); const absent = spawnSync(command, { cwd: empty, input: '{}', shell: true, encoding: 'utf8', timeout: 5000, windowsHide: true });
  assert.equal(absent.status, 0); assert.ok(JSON.parse(absent.stdout).systemMessage);
});
test('Windows PowerShell bootstrap finds the Harness above a nested Git repository', { skip: process.platform !== 'win32' }, t => {
  const root = fixture(t); bundle(root); const nested = path.join(root, '教学 仓库'); fs.mkdirSync(nested);
  const git = spawnSync('git', ['init', nested], { encoding: 'utf8', windowsHide: true }); assert.equal(git.status, 0, git.stderr);
  const command = readJson(root, '.codex/hooks.json').hooks.SessionStart[0].hooks[0].commandWindows;
  const result = spawnSync('powershell.exe', ['-NoProfile', '-NonInteractive', '-Command', command], {
    cwd: nested, input: JSON.stringify(payload('SessionStart')), encoding: 'utf8', timeout: 5000, windowsHide: true
  });
  assert.equal(result.status, 0, result.stderr); const output = JSON.parse(result.stdout);
  assert.match(output.hookSpecificOutput.additionalContext, /session-a/);
  assert.ok(readJson(root, runtime(`receipts/${key('session-a')}-SessionStart.json`)));
  assert.equal(fs.existsSync(path.join(nested, '.codex')), false);
});
test('doctor distinguishes simulated receipts from actual platform activation', t => {
  const root = fixture(t); bundle(root); handleHook(root, 'SessionStart', payload('SessionStart'));
  const result = spawnSync(process.execPath, [path.join(root, '.codex/harness/cli.mjs'), 'doctor'], { cwd: root, encoding: 'utf8', windowsHide: true });
  assert.equal(result.status, 0, result.stderr); const report = JSON.parse(result.stdout);
  assert.deepEqual(report.issues, []); assert.match(report.hookStatus, /尚无实际运行回执/);
});
