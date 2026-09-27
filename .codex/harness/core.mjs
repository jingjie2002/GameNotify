import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { fileURLToPath } from 'node:url';

export const ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '../..');
export const VERSION = '3.0.0';
export const now = () => new Date().toISOString();
export const hash = value => crypto.createHash('sha256').update(value).digest('hex');
export const key = value => hash(String(value)).slice(0, 24);
export const clip = (value, limit = 500) => String(value ?? '').replace(/[\x00-\x08\x0b\x0c\x0e-\x1f]/g, '').slice(0, limit);
export const runtime = relative => `.codex/harness/runtime/${relative}`;
export function inside(root, candidate) {
  const relative = path.relative(root, candidate);
  return relative === '' || (!relative.startsWith(`..${path.sep}`) && relative !== '..' && !path.isAbsolute(relative));
}
// All managed reads/writes reject links, traversal, ADS, and sibling-prefix tricks.
export function safePath(root, relative) {
  if (typeof relative !== 'string' || !relative || path.isAbsolute(relative) || /(^|[\\/])\.\.([\\/]|$)|:/.test(relative)) throw Error('路径必须是项目内相对路径');
  const base = fs.realpathSync(root);
  const full = path.resolve(base, relative);
  if (!inside(base, full)) throw Error('路径越界');
  let part = base;
  for (const component of path.relative(base, full).split(path.sep)) {
    if (!component) continue;
    part = path.join(part, component);
    if (fs.existsSync(part) || (() => { try { fs.lstatSync(part); return true; } catch { return false; } })()) {
      if (fs.lstatSync(part).isSymbolicLink()) throw Error(`不访问链接路径: ${relative}`);
      if (!inside(base, fs.realpathSync(part))) throw Error('实际路径越界');
    }
  }
  return full;
}
export function readJson(root, relative, fallback = null) {
  const full = safePath(root, relative);
  if (!fs.existsSync(full)) return fallback;
  if (fs.statSync(full).size > 262144) throw Error(`JSON 文件过大: ${relative}`);
  try { return JSON.parse(fs.readFileSync(full, 'utf8').replace(/^\uFEFF/, '')); }
  catch (error) { throw Error(`JSON 损坏，未覆盖: ${relative}: ${error.message}`); }
}
export function atomicJson(root, relative, data) {
  const full = safePath(root, relative);
  const contents = `${JSON.stringify(data, null, 2)}\n`;
  if (Buffer.byteLength(contents) > 262144) throw Error('状态超过大小上限');
  fs.mkdirSync(path.dirname(full), { recursive: true });
  safePath(root, relative);
  const temporary = `${full}.${crypto.randomUUID()}.tmp`;
  try {
    fs.writeFileSync(temporary, contents, { flag: 'wx' });
    fs.renameSync(temporary, full);
  } finally { if (fs.existsSync(temporary)) fs.unlinkSync(temporary); }
}
export function lock(root, name, fn) {
  const dir = safePath(root, runtime(`locks/${key(name)}`));
  fs.mkdirSync(path.dirname(dir), { recursive: true });
  try { fs.mkdirSync(dir); } catch { throw Error('记录正在更新或遗留锁待核对；请重试，不覆盖并发改动'); }
  try { return fn(); } finally { fs.rmdirSync(dir); }
}
export function settings(root) {
  const result = readJson(root, '.codex/harness/settings.json', {});
  const integer = (name, value, min, max) => Number.isInteger(result[name]) && result[name] >= min && result[name] <= max ? result[name] : value;
  return {
    contextChars: integer('contextChars', 2200, 600, 6000),
    taskLimit: integer('taskLimit', 8, 1, 20),
    snapshotSlots: integer('snapshotSlots', 5, 1, 20),
    stopPolicy: result.stopPolicy === 'require-once' ? 'require-once' : 'remind',
    guardPolicy: result.guardPolicy === 'off' ? 'off' : 'advisory',
    defaultExecution: result.defaultExecution === 'continuous' ? 'continuous' : 'batched'
  };
}
export function modelProfile(model) {
  if (/^gpt-6(?:-|$)/i.test(model || '')) return { family: 'gpt-6', guidance: '按当前授权自主推进；只问影响结果的缺项。完成必要检查后停止重复验证。保留结论、证据、未完成项与下一步，避免重复流程和长篇套话。' };
  if (/^gpt-5\.6(?:-|$)/i.test(model || '')) return { family: 'gpt-5.6', guidance: '围绕目标、约束与验收工作。保持简洁同时保留必要解释、真实证据、未完成项与下一步；教学不能只给答案。不要因短回答省略交付物或验证。' };
  return { family: 'generic', guidance: '按任务目标、授权与验收执行；保留事实证据和下一步。模型未知时使用通用约定，不猜测模型或推理档位。' };
}
export function fileFact(root, relative) {
  const full = safePath(root, relative);
  if (!fs.existsSync(full)) return { path: relative, exists: false };
  const stat = fs.statSync(full);
  if (!stat.isFile()) return { path: relative, exists: true, type: 'directory' };
  return { path: relative, exists: true, bytes: stat.size, modifiedAt: stat.mtime.toISOString(), ...(stat.size <= 1048576 ? { sha256: hash(fs.readFileSync(full)) } : {}) };
}
