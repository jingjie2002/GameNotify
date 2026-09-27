import fs from 'node:fs';
import path from 'node:path';
import { safePath, fileFact } from './core.mjs';

const SKIP = /^(?:\.git|node_modules|out|build|dist|vendor|\.runtime|\.venv|venv|tmp|temp|\.playwright-mcp|\.boss.*profile.*|\.tmp.*|\.gocache.*)$/i;
const MARKERS = ['README.md', 'CMakeLists.txt', 'package.json', 'pyproject.toml', 'go.mod', 'resume.typ', 'MISSION.md', 'CURRENT-LEARNING-STATE.md', 'START-HERE.md'];
// Inventory only. No keyword classifier, source mutation, dependency execution or secret reads.
export function discover(root) {
  const inventory = [];
  let visited = 0;
  function walk(relative, depth) {
    if (visited >= 80 || depth > 2) return;
    const directory = relative ? safePath(root, relative) : root;
    if (fs.lstatSync(directory).isSymbolicLink()) return;
    visited++;
    const entries = fs.readdirSync(directory, { withFileTypes: true }).sort((a, b) => a.name.localeCompare(b.name));
    const names = new Set(entries.map(entry => entry.name));
    const markers = MARKERS.filter(name => names.has(name));
    if (depth === 0 || markers.length) inventory.push({ directory: relative || '.', markers, children: depth === 0 ? entries.filter(e => !e.isSymbolicLink() && !SKIP.test(e.name)).slice(0, 35).map(e => e.name) : undefined });
    for (const entry of entries) {
      if (!entry.isDirectory() || entry.isSymbolicLink() || SKIP.test(entry.name) || entry.name === '.codex' || entry.name === '.agents') continue;
      walk(relative ? `${relative}/${entry.name}` : entry.name, depth + 1);
    }
  }
  walk('', 0);
  const stateCandidates = ['.codex/context/workspace-index.md', '.codex/context/current-status.md', '.codex/context/current-plan.md', '.codex/context/project-map.md', '.learning/teach/CURRENT-LEARNING-STATE.md', '.learning/teach/MISSION.md', '.interview-prep/evidence-index.md'];
  const states = stateCandidates.map(relative => fileFact(root, relative)).filter(f => f.exists);
  return { inventory, states, visitedDirectories: visited, bounded: true, guidance: '以上是候选入口和文件元数据，不是任务分类或当前事实。按用户请求选对象，定向读取相关段落，并核对日期、来源和后续修正。' };
}
