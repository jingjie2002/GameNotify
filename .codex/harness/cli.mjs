import fs from 'node:fs';
import path from 'node:path';
import { ROOT, VERSION, fileFact, modelProfile, readJson, runtime, safePath, settings } from './core.mjs';
import { bindTask, checkpoint, getTask, inspectTask, listTasks, startTask } from './tasks.mjs';
import { discover } from './discover.mjs';
import { install } from './install.mjs';

const [command = 'help', ...rest] = process.argv.slice(2);
function options(args) {
  const result = {};
  for (let i = 0; i < args.length; i++) {
    const name = args[i];
    if (!['--id', '--file', '--session', '--model', '--target', '--apply'].includes(name)) throw Error(`未知参数: ${name}`);
    if (name === '--apply') result.apply = true;
    else { const value = args[++i]; if (!value || value.startsWith('--')) throw Error(`参数缺值: ${name}`); result[name.slice(2)] = value; }
  }
  return result;
}
function doctor() {
  const manifest = readJson(ROOT, '.codex/harness/manifest.json');
  const issues = [];
  if (!manifest) issues.push('缺少发行清单');
  for (const [relative, expected] of Object.entries(manifest?.files || {})) {
    const fact = fileFact(ROOT, relative);
    if (!fact.exists) issues.push(`缺少文件: ${relative}`);
    else if (fact.sha256 !== expected) issues.push(`文件与发行版不同（可能是有意定制）: ${relative}`);
  }
  const receiptsDir = safePath(ROOT, runtime('receipts'));
  const receipts = fs.existsSync(receiptsDir) ? fs.readdirSync(receiptsDir).filter(name => name.endsWith('.json')).map(name => readJson(ROOT, runtime(`receipts/${name}`))).sort((a, b) => b.receivedAt.localeCompare(a.receivedAt)).slice(0, 12) : [];
  return { version: VERSION, node: process.version, nodeSupported: Number(process.versions.node.split('.')[0]) >= 18, settings: settings(ROOT), issues,
    receipts, tasks: listTasks(ROOT), hookStatus: receipts.some(r => r.origin === 'runtime') ? '收到运行回执；请核对事件和时间，不代表所有 hooks 均已验证' : '尚无实际运行回执；脚本自检不等于 Codex 已加载并信任 hooks',
    fallback: 'hooks 不可用时仍按 AGENTS 与工作流手动保存检查点，不阻塞原任务。',
    note: 'doctor 不修改配置、不调用模型、不查询账户额度，也不重新运行业务测试。' };
}
try {
  const args = options(rest);
  const input = () => { if (!args.file) throw Error('需要 --file 指向项目内 JSON 输入文件'); return readJson(ROOT, args.file); };
  let result;
  switch (command) {
    case 'doctor': result = doctor(); break;
    case 'scan': result = discover(ROOT); break;
    case 'tasks': result = listTasks(ROOT); break;
    case 'show': result = getTask(ROOT, args.id); break;
    case 'start': result = startTask(ROOT, input(), args.session); break;
    case 'bind': result = bindTask(ROOT, args.id, args.session); break;
    case 'checkpoint': result = checkpoint(ROOT, args.id, input()); break;
    case 'check': result = inspectTask(ROOT, args.id); break;
    case 'profile': result = modelProfile(args.model); break;
    case 'install': if (!args.target) throw Error('需要 --target 指定目标目录'); result = install(ROOT, args.target, Boolean(args.apply)); break;
    case 'help': result = { commands: ['doctor', 'scan', 'tasks', 'show --id ID', 'start --file RELATIVE.json [--session SESSION]', 'bind --id ID --session SESSION', 'checkpoint --id ID --file RELATIVE.json', 'check --id ID', 'profile --model MODEL', 'install --target DIRECTORY [--apply]'], docs: '.agents/skills/harness-workflow/SKILL.md', defaultInstall: '只预览变更，--apply 才写入；不修改未知冲突文件。' }; break;
    default: throw Error(`未知命令: ${command}`);
  }
  process.stdout.write(`${JSON.stringify(result, null, 2)}\n`);
} catch (error) { process.stderr.write(`${error.message}\n`); process.exitCode = 1; }
