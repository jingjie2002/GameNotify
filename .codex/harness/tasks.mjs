import fs from 'node:fs';
import path from 'node:path';
import crypto from 'node:crypto';
import { atomicJson, clip, key, lock, now, readJson, runtime, safePath, settings, fileFact } from './core.mjs';

const KINDS = ['development', 'learning', 'career', 'document', 'general'];
const STATES = ['active', 'paused', 'blocked', 'completed'];
export const taskPath = id => {
  if (!/^[a-zA-Z0-9_-]{1,64}$/.test(id || '')) throw Error('无效任务 ID');
  return runtime(`tasks/${id}.json`);
};
export const sessionPath = id => runtime(`sessions/${key(id)}.json`);
export function listTasks(root) {
  const dir = safePath(root, runtime('tasks'));
  if (!fs.existsSync(dir)) return [];
  return fs.readdirSync(dir).filter(name => /^[\w-]+\.json$/.test(name)).map(name => {
    const task = getTask(root, name.slice(0, -5));
    return { id: task.id, title: task.title, kind: task.kind, status: task.status, updatedAt: task.updatedAt, progressRef: task.progressRef || null };
  }).sort((a, b) => b.updatedAt.localeCompare(a.updatedAt));
}
const nonempty = (value, label, max = 1600) => {
  if (typeof value !== 'string' || !value.trim() || value.length > max) throw Error(`${label} 必须是非空短文本（最多 ${max} 字符）`);
  return value.trim();
};
const texts = (values, label, required = false) => {
  if (!Array.isArray(values) || values.length > 30 || (required && !values.length)) throw Error(`${label} 应为短文本数组`);
  return values.map(value => nonempty(value, label));
};
function reference(root, ref) {
  if (ref == null || ref === '') return null;
  nonempty(ref, '进度路径', 500);
  const full = safePath(root, ref);
  if (!fs.existsSync(full) || !fs.statSync(full).isFile()) throw Error('指定的专用进度文件不存在');
  return ref;
}
export function getTask(root, id) {
  const task = readJson(root, taskPath(id));
  if (!task) throw Error('任务不存在');
  if (task.schemaVersion !== 1 || task.id !== id || !Number.isInteger(task.revision) || task.revision < 1
    || !STATES.includes(task.status) || !KINDS.includes(task.kind) || typeof task.updatedAt !== 'string'
    || typeof task.title !== 'string' || !Array.isArray(task.artifacts)) throw Error('任务结构损坏，保留原记录，请核对历史版本');
  return task;
}
export function bindTask(root, id, sessionId) {
  getTask(root, id);
  if (!sessionId) return { bound: false, reason: '未提供会话 ID；记录仍可通过 tasks 列表恢复' };
  return lock(root, `session:${sessionId}`, () => {
    const current = readJson(root, sessionPath(sessionId), { sessionId });
    current.taskId = id;
    current.boundTurn = current.turnId || null;
    current.updatedAt = now();
    atomicJson(root, sessionPath(sessionId), current);
    return { bound: Boolean(current.boundTurn), taskId: id, turnId: current.boundTurn };
  });
}
export function startTask(root, input, sessionId) {
  const id = `task-${crypto.randomUUID().slice(0, 8)}`;
  if (!KINDS.includes(input.kind)) throw Error('未知任务类别');
  const createdAt = now();
  const task = {
    schemaVersion: 1, id, revision: 1, title: nonempty(input.title, '标题', 120), kind: input.kind,
    goal: nonempty(input.goal, '目标'), acceptance: texts(input.acceptance, '验收', true),
    constraints: texts(input.constraints || [], '约束'), progressRef: reference(root, input.progressRef),
    execution: input.execution === 'continuous' ? 'continuous' : input.execution === 'batched' ? 'batched' : settings(root).defaultExecution,
    status: 'active', batch: nonempty(input.batch, '本批目标'), next: nonempty(input.next, '下一步'),
    summary: '', verified: [], unverified: [], remaining: texts(input.remaining || [], '剩余工作'), artifacts: [],
    createdAt, updatedAt: createdAt, checkpointAt: null
  };
  lock(root, id, () => atomicJson(root, taskPath(id), task));
  const binding = bindTask(root, id, sessionId);
  return { task, binding };
}
export function checkpoint(root, id, input) {
  return lock(root, id, () => {
    const old = getTask(root, id);
    if (input.expectedRevision !== old.revision) throw Error(`版本冲突：当前 revision=${old.revision}，请重读后合并`);
    if (!STATES.includes(input.status)) throw Error('未知任务状态');
    const verified = texts(input.verified || [], '验证');
    const unverified = texts(input.unverified || [], '未验证');
    const remaining = texts(input.remaining || [], '剩余工作');
    if (input.status === 'completed' && (!verified.length || unverified.length || remaining.length)) throw Error('整体完成需要验证记录，且无未验证或剩余验收项');
    if (input.status !== 'completed') nonempty(input.next, '下一步');
    if (input.status === 'blocked') nonempty(input.blocker, '阻塞原因');
    const artifacts = texts(input.artifacts || [], '成果路径').map(relative => {
      if (!fileFact(root, relative).exists) throw Error(`成果不存在: ${relative}`);
      return relative;
    });
    const progressRef = input.progressRef === undefined ? old.progressRef : reference(root, input.progressRef);
    const updatedAt = now();
    const next = {
      ...old, revision: old.revision + 1, status: input.status,
      summary: nonempty(input.summary, '简短结果'), next: input.status === 'completed' ? clip(input.next || '', 1600) : input.next.trim(),
      batch: input.batch === undefined ? old.batch : nonempty(input.batch, '本批目标'),
      constraints: input.constraints === undefined ? old.constraints : texts(input.constraints, '约束'),
      progressRef, verified, unverified, remaining, artifacts,
      blocker: input.status === 'blocked' ? input.blocker.trim() : null, updatedAt, checkpointAt: updatedAt,
      progressFact: progressRef ? fileFact(root, progressRef) : null
    };
    // Retain five previous versions without touching user-owned histories.
    atomicJson(root, runtime(`history/${id}/${old.revision % 5}.json`), old);
    atomicJson(root, taskPath(id), next);
    return next;
  });
}
export function inspectTask(root, id) {
  const task = getTask(root, id);
  const warnings = [];
  if (task.progressRef) {
    const fact = fileFact(root, task.progressRef);
    if (!fact.exists) warnings.push('专用进度文件已不在原位置');
    else if (task.progressFact && (fact.sha256 ? fact.sha256 !== task.progressFact.sha256 : fact.modifiedAt !== task.progressFact.modifiedAt)) warnings.push('专用进度文件在检查点之后变化，请核对最新证据');
  }
  for (const artifact of task.artifacts) if (!fileFact(root, artifact).exists) warnings.push(`成果路径失效: ${artifact}`);
  return { task, warnings, note: '记录中的验证是助手提供的证据摘要；该检查不重新运行业务测试，也不判断用户已掌握知识。' };
}
