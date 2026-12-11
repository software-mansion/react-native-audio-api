#!/usr/bin/env node
// Lints agent-facing docs (CLAUDE.md files, .claude/**, .cursor/rules/**) for what
// rots silently: file references that no longer resolve, skill frontmatter that
// fails to load, and skill bodies past the size Claude Code loads comfortably.
import { execFileSync } from 'node:child_process';
import { readFileSync } from 'node:fs';
import path from 'node:path';
import { fileURLToPath } from 'node:url';

const REPO_ROOT = path.resolve(path.dirname(fileURLToPath(import.meta.url)), '..');
const MAX_SKILL_LINES = 500;
const MAX_DESCRIPTION_CHARS = 1024;
const SEARCH_ROOTS = [
  '',
  '.claude/skills',
  'packages/react-native-audio-api',
  'packages/react-native-audio-api/common/cpp',
  'packages/react-native-audio-api/common/cpp/audioapi',
  'packages/react-native-audio-api/src',
  'packages/react-native-audio-api/android/src/main',
  'packages/react-native-audio-api/android/src/main/java/com/swmansion/audioapi',
  'packages/react-native-audio-api/ios/audioapi',
  'apps/common-app/src',
];
const FILE_EXTENSIONS =
  /\.(h|hpp|cpp|mm|m|kt|java|ts|tsx|js|mjs|cjs|json|ya?ml|md|mdx|sh|gradle|podspec|swift|txt|cmake)$/;

const trackedFiles = execFileSync('git', ['ls-files', '-z'], { cwd: REPO_ROOT, encoding: 'utf8' })
  .split('\0')
  .filter(Boolean);
const trackedFileSet = new Set(trackedFiles);
const trackedBasenames = new Set(trackedFiles.map((file) => path.basename(file)));
const trackedDirectories = new Set(
  trackedFiles.flatMap((file) => {
    const parts = file.split('/');
    return parts.slice(1).map((_, i) => parts.slice(0, i + 1).join('/'));
  }),
);

const agentDocs = trackedFiles.filter(
  (file) =>
    path.basename(file) === 'CLAUDE.md' ||
    path.basename(file) === 'AGENTS.md' ||
    (file.startsWith('.claude/') && file.endsWith('.md')) ||
    file.startsWith('.cursor/rules/'),
);
const skillNames = new Set(
  trackedFiles
    .filter((file) => /^\.claude\/skills\/[^/]+\/SKILL\.md$/.test(file))
    .map((file) => file.split('/')[2]),
);

const problems = [];
const report = (file, line, message) => problems.push(`${file}:${line}: ${message}`);

function resolves(reference, docFile) {
  const cleaned = reference.replace(/[:#].*$/, '').replace(/\/$/, '');
  if (!cleaned.includes('/')) {
    return trackedBasenames.has(cleaned);
  }
  const candidates = [
    path.join(path.dirname(docFile), cleaned),
    ...SEARCH_ROOTS.map((root) => path.join(root, cleaned)),
  ].map((candidate) => path.normalize(candidate));
  return candidates.some(
    (candidate) => trackedDirectories.has(candidate) || trackedFileSet.has(candidate),
  );
}

function looksLikeRepoPath(token) {
  if (/[\s<>*{}$()|,'"]/.test(token) || token.startsWith('http') || token.startsWith('~')) {
    return false;
  }
  if (token.startsWith('/') || token.startsWith('-') || token.includes('::') || token.includes('@')) {
    return false;
  }
  const bare = token.replace(/[:#].*$/, '');
  if (FILE_EXTENSIONS.test(bare)) {
    return /^[\w./-]*\w[\w-]*\.\w+$/.test(bare);
  }
  // An extensionless token is a path only when its first segment is a directory we track,
  // which keeps lint-rule ids (`tsdoc/syntax`) and package subpaths out.
  const firstSegment = bare.split('/')[0];
  return (
    /^[\w.-]+(\/[\w.-]+)+\/?$/.test(bare) &&
    SEARCH_ROOTS.some((root) => trackedDirectories.has(path.join(root, firstSegment)))
  );
}

function checkReferences(file, lines) {
  // CommonMark: a fence closes only on a bare run of the opening character at least as long.
  let openFence = null;
  lines.forEach((text, index) => {
    const fence = text.match(/^ {0,3}(`{3,}|~{3,})(.*)$/);
    if (fence) {
      const [, marker, rest] = fence;
      if (!openFence) {
        openFence = marker;
      } else if (
        marker[0] === openFence[0] &&
        marker.length >= openFence.length &&
        rest.trim() === ''
      ) {
        openFence = null;
      }
      return;
    }
    if (openFence || text.includes('check-agent-docs: ignore')) {
      return;
    }
    for (const [, token] of text.matchAll(/`([^`\n]+)`/g)) {
      if (looksLikeRepoPath(token) && !resolves(token, file)) {
        report(file, index + 1, `\`${token}\` does not resolve to a tracked file or directory`);
      }
    }
    for (const [reference] of text.matchAll(/\b[\w-]+\.md\b/g)) {
      const name = reference.slice(0, -3);
      if (skillNames.has(name) && !trackedBasenames.has(reference)) {
        report(file, index + 1, `refer to the skill as \`${name}\`, not \`${reference}\``);
      }
    }
  });
}

function checkSkillFrontmatter(file, content, lines) {
  const frontmatter = content.match(/^---\n([\s\S]*?)\n---\n/);
  if (!frontmatter) {
    report(file, 1, 'missing YAML frontmatter');
    return;
  }
  const directory = file.split('/')[2];
  const name = frontmatter[1].match(/^name:\s*(.+)$/m)?.[1].trim();
  if (name !== directory) {
    report(file, 2, `frontmatter name \`${name}\` must equal the directory name \`${directory}\``);
  }
  const description = frontmatter[1]
    .match(/^description:\s*>?-?\s*\n?([\s\S]*?)(?=^\S[\w-]*:|$(?![\s\S]))/m)?.[1]
    .replace(/\s+/g, ' ')
    .trim();
  if (!description) {
    report(file, 2, 'frontmatter needs a description');
  } else if (description.length > MAX_DESCRIPTION_CHARS) {
    report(file, 2, `description is ${description.length} chars, limit ${MAX_DESCRIPTION_CHARS}`);
  }
  if (lines.length > MAX_SKILL_LINES) {
    report(file, MAX_SKILL_LINES, `SKILL.md is ${lines.length} lines, limit ${MAX_SKILL_LINES}`);
  }
}

for (const file of agentDocs) {
  const content = readFileSync(path.join(REPO_ROOT, file), 'utf8');
  const lines = content.split('\n');
  checkReferences(file, lines);
  if (file.endsWith('/SKILL.md')) {
    checkSkillFrontmatter(file, content, lines);
  }
}

if (problems.length > 0) {
  console.error(problems.join('\n'));
  console.error(`\n${problems.length} problem(s) in agent docs.`);
  process.exit(1);
}
console.log(`Agent docs OK (${agentDocs.length} files).`);
