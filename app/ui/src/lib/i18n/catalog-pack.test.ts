/// <reference types="node" />
import { createHash } from 'node:crypto';
import { mkdtempSync, readFileSync, rmSync } from 'node:fs';
import { tmpdir } from 'node:os';
import { join, resolve } from 'node:path';
import { gunzipSync } from 'node:zlib';
import ts from 'typescript';
import { describe, expect, it, onTestFinished, vi } from 'vitest';
import { keysHashOf, packCatalogs } from '../../../scripts/pack-catalogs';
import {
  keysOf,
  packMessages,
  unpackLocalePack,
  unpackMessages,
  withFrenchSpaces,
} from './catalog-pack';
import catalogKeys from './catalog-keys';
import en, { type Catalog } from './locales/en';

/** The catalogues as built: packed by the plugin, rebuilt when loaded. */
const built = import.meta.glob<Catalog>('./locales/*.ts', { import: 'default' });
/** The same files as written. */
const sources = import.meta.glob<string>('./locales/*.ts', {
  query: '?raw',
  import: 'default',
  eager: true,
});

/** The path of a file of this folder, as the build gives a module's id. */
const I18N_DIR = resolve(process.cwd(), 'src/lib/i18n');

/** A catalogue file evaluated as it is written, without the build. */
function evaluate(source: string): Catalog {
  const { outputText } = ts.transpileModule(source, {
    compilerOptions: { module: ts.ModuleKind.CommonJS, target: ts.ScriptTarget.ES2022 },
  });
  const module = { exports: {} as { default?: Catalog } };
  new Function('module', 'exports', outputText)(module, module.exports);
  if (module.exports.default === undefined) throw new Error('No default export.');
  return module.exports.default;
}

/** French as written, with `edit` applied to its `nav` group. */
function frenchWith(edit: (nav: Record<string, unknown>) => void): Catalog {
  const french = structuredClone(evaluate(sources['./locales/fr.ts']));
  edit(french.nav as unknown as Record<string, unknown>);
  return french;
}

/** Runs the plugin on a module of `catalog` at `file` of this folder. */
async function transform(catalog: Catalog, file = './locales/fr.ts') {
  const context = {
    addWatchFile: vi.fn(),
    warn: vi.fn(),
    error: (message: string): never => {
      throw new Error(message);
    },
  };
  // The hook as the plugin defines it, a plain function, with the context it uses.
  const run = packCatalogs().transform as unknown as (
    this: typeof context,
    code: string,
    id: string,
  ) => unknown;
  const result = await run.call(
    context,
    `const catalog = ${JSON.stringify(catalog)};\nexport default catalog;`,
    resolve(I18N_DIR, file),
  );
  return { result, context };
}

// Test catalogues: the shape and messages matter here, not the Catalog type.
const english = {
  nav: { settings: 'Settings', remote: 'Remote' },
  counts: { items: { one: '{count} item', other: '{count} items' } },
  app: { name: 'Harmony-NG' },
} as unknown as Catalog;
const french = {
  app: { name: 'Harmony-NG' },
  counts: {
    items: { one: '{count} élément', many: '{count} d’éléments', other: '{count} éléments' },
  },
  nav: { remote: 'Télécommande', settings: 'Paramètres' },
} as unknown as Catalog;

describe('catalog packing', () => {
  it("packs along English's keys, with the translation's own plural forms", () => {
    const { messages, missing, extra } = packMessages(english, french);

    expect(messages).toEqual([
      'Paramètres',
      'Télécommande',
      { one: '{count} élément', many: '{count} d’éléments', other: '{count} éléments' },
      'Harmony-NG',
    ]);
    expect([missing, extra]).toEqual([[], []]);
    expect(unpackMessages(keysOf(english), messages)).toEqual(french);
  });

  it("gives a key the translation lacks English's message", () => {
    const withoutRemote = { ...french, nav: { settings: 'Paramètres' } } as unknown as Catalog;
    const { messages, missing } = packMessages(english, withoutRemote);

    expect(messages).toEqual(['Paramètres', 'Remote', expect.anything(), 'Harmony-NG']);
    expect(missing).toEqual(['nav.remote']);
    expect(unpackMessages(keysOf(english), messages).nav.remote).toBe('Remote');
  });

  it('names a key English does not have, and a message where English has a group', () => {
    const odd = { ...french, nav: 'Navigation', extra: { a: 'A' } } as unknown as Catalog;

    expect(packMessages(english, odd)).toMatchObject({
      missing: ['nav.settings', 'nav.remote'],
      extra: ['nav', 'extra'],
    });
  });

  it('keeps every other French message under its key when one is missing or renamed', () => {
    const withoutActivities = frenchWith((nav) => delete nav.activities);
    const renamed = frenchWith((nav) => {
      nav.zzz_activities = nav.activities;
      delete nav.activities;
    });

    const packed = packMessages(en, withoutActivities);
    expect(packed.missing).toEqual(['nav.activities']);
    expect(unpackMessages(catalogKeys, packed.messages)).toEqual(
      frenchWith((nav) => (nav.activities = en.nav.activities)),
    );
    expect(packMessages(en, renamed)).toMatchObject({
      missing: ['nav.activities'],
      extra: ['nav.zzz_activities'],
    });
  });

  it('refuses messages that do not match the number of English keys', () => {
    const { messages } = packMessages(english, french);

    expect(() => unpackMessages(keysOf(english), messages.slice(1))).toThrow(
      'The catalogue has 3 messages, English 4.',
    );
    expect(() => unpackMessages(keysOf(english), [...messages, 'Extra'])).toThrow(
      'The catalogue has 5 messages, English 4.',
    );
  });
});

describe('withFrenchSpaces()', () => {
  // Written out: a no-break space cannot be told from a normal one in the source.
  const nbsp = '\u00a0';

  it.each([
    ['Touche « OK » : rien', `Touche «${nbsp}OK${nbsp}»${nbsp}: rien`],
    ['Supprimer {name} ?', `Supprimer {name}${nbsp}?`],
    ['Trop long ; raccourcissez !', `Trop long${nbsp}; raccourcissez${nbsp}!`],
    [
      'Dites « Quoi ? », (ou « Non ! »).',
      `Dites «${nbsp}Quoi${nbsp}?${nbsp}», (ou «${nbsp}Non${nbsp}!${nbsp}»).`,
    ],
  ])('keeps the punctuation of "%s" with its word', (written, shown) => {
    expect(withFrenchSpaces(written)).toBe(shown);
  });

  it('does every plural form', () => {
    expect(withFrenchSpaces({ one: '{count} pas : {a}', other: '{count} pas : {b}' })).toEqual({
      one: `{count} pas${nbsp}: {a}`,
      other: `{count} pas${nbsp}: {b}`,
    });
  });

  it.each([
    'https://example.com:8443/?a=1;b=2',
    'De 10:30 à 11:45',
    'BT:SCRIPT: et un script, ou G:<protocole>:…',
    'Un mot :valeur',
    `Déjà fait${nbsp}: rien`,
  ])('leaves "%s" as it is', (text) => {
    expect(withFrenchSpaces(text)).toBe(text);
  });

  it('leaves no space a line can break at in French, and touches no other language', async () => {
    const textsOf = async (code: string) => JSON.stringify(await built[`./locales/${code}.ts`]());
    const french = await textsOf('fr');

    expect(french.match(/[^"]{0,30}(?:« | »| [:;?!](?=[ »)…"]))/g)).toBeNull();
    expect(french).toContain(`${nbsp}:`);
    for (const code of ['de', 'en', 'es', 'it', 'nb', 'nl', 'nn'])
      expect(await textsOf(code)).not.toContain(nbsp);
  });
});

describe('packCatalogs()', () => {
  it('packs a catalogue without importing English, and watches it', async () => {
    const { result, context } = await transform(evaluate(sources['./locales/fr.ts']));

    expect((await transform(en, './catalog-pack.ts')).result).toBeNull();
    expect(result).toEqual({
      code: expect.stringMatching(
        /^import keys from '\.\.\/catalog-keys';\nimport \{ unpackMessages \} from '\.\.\/catalog-pack';\nexport default unpackMessages\(keys, \["/,
      ),
      map: null,
    });
    expect(context.addWatchFile).toHaveBeenCalledWith(resolve(I18N_DIR, './locales/en.ts'));
    expect(context.warn).not.toHaveBeenCalled();
  });

  it('replaces the shared keys with the keys alone', async () => {
    const { result, context } = await transform(en, './catalog-keys.ts');

    expect(result).toEqual({
      code: `export default ${JSON.stringify(keysOf(en))};`,
      map: null,
    });
    expect(context.addWatchFile).toHaveBeenCalledWith(resolve(I18N_DIR, './locales/en.ts'));
  });

  it('stops the build on a renamed key, naming it', async () => {
    const renamed = frenchWith((nav) => {
      nav.zzz_activities = nav.activities;
      delete nav.activities;
    });

    await expect(transform(renamed)).rejects.toThrow(
      'fr.ts: keys English does not have, or not as a message: nav.zzz_activities',
    );
  });

  it('warns about a missing key, shipped in English', async () => {
    const { result, context } = await transform(frenchWith((nav) => delete nav.activities));

    expect(context.warn).toHaveBeenCalledWith('fr.ts: missing, shown in English: nav.activities');
    expect((result as { code: string }).code).toContain(JSON.stringify(en.nav.activities));
  });

  it('packs BCP 47 locale filenames with subtags such as zh-Hant.ts', async () => {
    const { result, context } = await transform(
      evaluate(sources['./locales/fr.ts']),
      './locales/zh-Hant.ts',
    );

    expect(result).toEqual({
      code: expect.stringMatching(
        /^import keys from '\.\.\/catalog-keys';\nimport \{ unpackMessages \} from '\.\.\/catalog-pack';\nexport default unpackMessages\(keys, \["/,
      ),
      map: null,
    });
    expect(context.addWatchFile).toHaveBeenCalledWith(resolve(I18N_DIR, './locales/en.ts'));
  });

  it('validates keysHash and shape when unpacking an on-demand locale pack', () => {
    const keys = keysOf(english);
    const hash = keysHashOf(keys);
    const { messages } = packMessages(english, french);

    expect(hash).toMatch(/^[0-9a-f]{12}$/);
    expect(keysHashOf(keys)).toBe(hash);
    expect(unpackLocalePack(keys, hash, { code: 'fr', keysHash: hash, messages })).toEqual(french);
    expect(() =>
      unpackLocalePack(keys, hash, { code: 'fr', keysHash: '000000000000', messages }),
    ).toThrow(/does not match this app version/);
    expect(() => unpackLocalePack(keys, hash, { bad: true })).toThrow(/invalid format/);
  });

  it('emits verified standalone gzipped locale packs and index.json in on-demand mode', async () => {
    const outDir = mkdtempSync(join(tmpdir(), 'locale-packs-'));
    onTestFinished(() => rmSync(outDir, { recursive: true, force: true }));
    const plugin = packCatalogs({ onDemand: true, outDir });

    const runConfig = plugin.config as unknown as (
      cfg: { root?: string },
      env: { command: string },
    ) => Promise<{ define: Record<string, string> }>;
    const cfg = await runConfig({ root: process.cwd() }, { command: 'build' });
    expect(cfg.define.__ON_DEMAND_LOCALES__).toBe('true');

    const runClose = plugin.closeBundle as unknown as () => Promise<void>;
    await runClose();

    const index = JSON.parse(readFileSync(join(outDir, 'index.json'), 'utf8')) as {
      keysHash: string;
      locales: Record<string, { file: string; size: number; sha256: string }>;
    };
    const expectedHash = keysHashOf(keysOf(en));
    expect(index.keysHash).toBe(expectedHash);
    expect(Object.keys(index.locales)).toEqual(['de', 'es', 'fr', 'it', 'nb', 'nl', 'nn']);
    expect(index.locales).not.toHaveProperty('en');

    const frMeta = index.locales.fr;
    const gz = readFileSync(join(outDir, frMeta.file));
    expect(gz.byteLength).toBe(frMeta.size);
    expect(gz.readUInt32LE(4)).toBe(0); // reproducible gzip mtime
    expect(createHash('sha256').update(gz).digest('hex')).toBe(frMeta.sha256);

    const parsed = JSON.parse(gunzipSync(gz).toString('utf8'));
    const writtenFr = evaluate(sources['./locales/fr.ts']);
    const expectedFr = packMessages(en, writtenFr).messages.map(withFrenchSpaces);
    expect(unpackLocalePack(keysOf(en), expectedHash, parsed)).toEqual(
      unpackMessages(keysOf(en), expectedFr),
    );
  });

  it.each(Object.keys(built))('loads %s with every message as written', async (path) => {
    const written = evaluate(sources[path]);
    const { messages } = packMessages(en, written);
    const shown = path === './locales/fr.ts' ? messages.map(withFrenchSpaces) : messages;
    expect(await built[path]()).toEqual(unpackMessages(catalogKeys, shown));
  });
});
