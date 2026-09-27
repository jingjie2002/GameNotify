import fs from 'node:fs';
import { ROOT, VERSION, atomicJson, hash, safePath } from './core.mjs';

// Explicit distribution list: never package a user's business files or runtime data.
export const files = [
  'AGENTS.md', 'HARNESS-README.md', '.codex/config.toml', '.codex/hooks.json',
  ...['.gitignore', 'settings.json', 'core.mjs', 'tasks.mjs', 'discover.mjs', 'hook.mjs', 'cli.mjs', 'install.mjs', 'build.mjs', 'legacy-v1.json', 'tests/harness.test.mjs', 'docs/DESIGN.md', 'docs/MIGRATION.md', 'docs/VALIDATION.md'].map(p => `.codex/harness/${p}`),
  ...['harness-workflow', 'harness-maintenance'].flatMap(name => ['SKILL.md', 'agents/openai.yaml'].map(p => `.agents/skills/${name}/${p}`)),
  ...['development', 'learning', 'career', 'documents'].map(name => `.agents/skills/harness-workflow/references/${name}.md`)
];
const events = ['SessionStart', 'UserPromptSubmit', 'PreToolUse', 'PostToolUse', 'PreCompact', 'Stop', 'Interrupt', 'SessionEnd'];
const hooks = {};
for (const event of events) {
  // All command content is static. No project path, prompt, or other user data is interpolated.
  const code = `const fs=require('node:fs'),p=require('node:path'),u=require('node:url');let d=process.cwd(),f;for(;;){const c=p.join(d,'.codex','harness','hook.mjs');if(fs.existsSync(c)){f=c;break;}const up=p.dirname(d);if(up===d)break;d=up;}if(f){import(u.pathToFileURL(f).href).then(m=>m.run('${event}')).catch(()=>process.stdout.write(JSON.stringify({systemMessage:'Harness hook could not load; use manual checkpoints.'})));}else{process.stdout.write(JSON.stringify({systemMessage:'Harness root not found; use manual checkpoints.'}));}`;
  const command = `node -e "${code}"`;
  const matcher = ['PreToolUse', 'PostToolUse'].includes(event) ? '^(Bash|exec_command|functions\\.exec_command|shell_command|functions\\.shell_command|apply_patch|Edit|Write)$'
    : event === 'SessionStart' ? '^(startup|resume|clear|compact)$' : null;
  hooks[event] = [{ ...(matcher ? { matcher } : {}), hooks: [{ type: 'command', command, commandWindows: command,
    timeout: ['Interrupt', 'SessionEnd'].includes(event) ? 3 : 5, additionalContextLimit: 6000 }] }];
}
atomicJson(ROOT, '.codex/hooks.json', { description: 'Codex Harness v3: local checkpoints, short context and advisory checks. Review and trust before use.', hooks });
const hashes = {};
for (const relative of files.sort()) hashes[relative] = hash(fs.readFileSync(safePath(ROOT, relative)));
atomicJson(ROOT, '.codex/harness/manifest.json', { schemaVersion: 1, package: 'codex-harness-template', version: VERSION, files: hashes });
process.stdout.write(`${JSON.stringify({ version: VERSION, files: files.length + 1, note: 'Manifest rebuilt. Run tests before distributing; no runtime or business data included.' })}\n`);
