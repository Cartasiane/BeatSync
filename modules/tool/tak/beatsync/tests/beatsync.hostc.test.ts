import { execFileSync } from 'node:child_process';
import { mkdtempSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import path from 'node:path';
import { test } from 'vitest';

test('BeatSync reads the external channels and tracks synthetic electronic beats', () => {
  const here = import.meta.dirname;
  const work = mkdtempSync(path.join(tmpdir(), 'beatsync-'));
  try {
    const binary = path.join(work, 'beatsync');
    execFileSync('cc', [
      '-std=c11', '-Wall', '-Wextra', '-Werror', '-O2',
      '-I', path.resolve(here, '../../../../../sdk/include'),
      path.join(here, 'beatsync-host.c'), path.join(here, '../src/detector.c'),
      '-lm', '-o', binary,
    ]);
    execFileSync(binary);
  } finally {
    rmSync(work, { recursive: true, force: true });
  }
});
