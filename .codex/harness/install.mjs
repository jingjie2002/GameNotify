import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { atomicJson, hash, now, readJson, safePath } from './core.mjs';

function digest(root, relative) {
  const full = safePath(root, relative);
  if (!fs.existsSync(full)) return null;
  if (!fs.statSync(full).isFile()) throw Error(`目标不是普通文件: ${relative}`);
  return hash(fs.readFileSync(full));
}
export function planInstall(source, target) {
  if (!fs.existsSync(target) || !fs.statSync(target).isDirectory()) throw Error('目标目录必须已经存在');
  if (fs.lstatSync(target).isSymbolicLink()) throw Error('安装目标不能是链接');
  target = fs.realpathSync(target);
  if (path.parse(target).root === target) throw Error('不能安装到磁盘根目录');
  const manifest = readJson(source, '.codex/harness/manifest.json');
  if (manifest?.package !== 'codex-harness-template' || manifest?.schemaVersion !== 1) throw Error('无有效发行清单');
  const legacy = readJson(source, '.codex/harness/legacy-v1.json', { files: {} });
  const previous = readJson(target, '.codex/harness/manifest.json');
  if (previous && (previous.package !== manifest.package || previous.schemaVersion !== 1)) throw Error('目标清单不属于该 Harness');
  const files = { ...manifest.files, '.codex/harness/manifest.json': digest(source, '.codex/harness/manifest.json') };
  const operations = [], conflicts = [];
  for (const [relative, expected] of Object.entries(files)) {
    if (digest(source, relative) !== expected) throw Error(`发行文件已变化，请先重新验证打包: ${relative}`);
    const existing = digest(target, relative);
    if (existing === expected) continue;
    const known = existing === legacy.files?.[relative] || existing === previous?.files?.[relative]
      || (relative === '.codex/harness/manifest.json' && Boolean(previous));
    if (existing && !known) conflicts.push(relative);
    else operations.push({ path: relative, action: existing ? 'update' : 'add', before: existing, after: expected });
  }
  // Retire only byte-identical stock automation. Preserve context, reports, custom skills and execution policies.
  for (const [relative, expected] of Object.entries(legacy.files || {})) {
    if (Object.hasOwn(files, relative)) continue;
    if (!/^\.codex\/hooks\/|^\.agents\/skills\/codex-harness-(?:init|mode)\//.test(relative)) continue;
    const existing = digest(target, relative);
    if (existing === null) continue;
    if (existing === expected) operations.push({ path: relative, action: 'remove-stock-legacy', before: existing, after: null });
    else conflicts.push(relative);
  }
  return { target, version: manifest.version, operations, conflicts, preserved: '既有课程、源码、简历、历史、.rules 执行策略及未列出的文件全部保留。', requiresHookTrustReview: true };
}
export function install(source, target, apply = false) {
  const plan = planInstall(source, target);
  if (!apply) return { ...plan, applied: false };
  if (plan.conflicts.length) throw Error(`存在自定义冲突，尚未写入任何文件：${plan.conflicts.join(', ')}`);
  if (!plan.operations.length) return { ...plan, applied: true, changed: 0 };
  const id = `${new Date().toISOString().replace(/[:.]/g, '-')}-${crypto.randomUUID().slice(0, 8)}`;
  const backupRelative = `.codex/harness-backups/${id}`;
  // Validate and stage every byte before the first project-file mutation.
  const staged = plan.operations.map(operation => {
    if (digest(plan.target, operation.path) !== operation.before) throw Error('预览后目标已变化，安装已停止');
    return { ...operation, old: operation.before ? fs.readFileSync(safePath(plan.target, operation.path)) : null,
      bytes: operation.after ? fs.readFileSync(safePath(source, operation.path)) : null };
  });
  for (const entry of staged) if (entry.old) {
    const backup = safePath(plan.target, `${backupRelative}/files/${entry.path}`);
    fs.mkdirSync(path.dirname(backup), { recursive: true });
    fs.writeFileSync(backup, entry.old, { flag: 'wx' });
  }
  atomicJson(plan.target, `${backupRelative}/transaction.json`, { at: now(), operations: plan.operations, status: 'prepared' });
  const applied = [];
  function replace(relative, bytes) {
    const full = safePath(plan.target, relative);
    if (bytes === null) { if (fs.existsSync(full)) fs.unlinkSync(full); return; }
    fs.mkdirSync(path.dirname(full), { recursive: true });
    const temporary = `${full}.${crypto.randomUUID()}.tmp`;
    try { fs.writeFileSync(temporary, bytes, { flag: 'wx' }); fs.renameSync(temporary, full); }
    finally { if (fs.existsSync(temporary)) fs.unlinkSync(temporary); }
  }
  try {
    for (const entry of staged) {
      if (digest(plan.target, entry.path) !== entry.before) throw Error(`并发修改，停止安装: ${entry.path}`);
      replace(entry.path, entry.bytes);
      applied.push(entry);
    }
    atomicJson(plan.target, `${backupRelative}/transaction.json`, { at: now(), operations: plan.operations, status: 'applied' });
    return { ...plan, applied: true, changed: applied.length, backup: backupRelative, note: '未绕过项目或 hook 信任。新/变更 hooks 需要由 Codex 正常审核信任。' };
  } catch (error) {
    const unrestored = [];
    for (const entry of applied.reverse()) {
      try {
        if (digest(plan.target, entry.path) !== entry.after) { unrestored.push(entry.path); continue; }
        replace(entry.path, entry.old);
      } catch { unrestored.push(entry.path); }
    }
    atomicJson(plan.target, `${backupRelative}/transaction.json`, { at: now(), operations: plan.operations, status: 'failed', unrestored });
    throw Error(`安装未完成，已回滚可安全恢复的文件；备份 ${backupRelative}；待核对 ${unrestored.join(', ') || '无'}。${error.message}`);
  }
}
