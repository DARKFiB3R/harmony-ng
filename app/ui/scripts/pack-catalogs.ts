import { createHash } from 'node:crypto';
import { mkdir, readdir, readFile, rm, writeFile } from 'node:fs/promises';
import { basename, dirname, join, resolve } from 'node:path';
import { gzipSync } from 'node:zlib';
import { transformWithOxc, type Plugin } from 'vite';
import type { Catalog } from '../src/lib/i18n/locales/en.ts';
import {
  keysOf,
  packMessages,
  withFrenchSpaces,
  type CatalogKeys,
} from '../src/lib/i18n/catalog-pack.ts';

/** A catalogue module, `src/lib/i18n/locales/<code>.ts` (BCP 47 tags like `fr.ts`, `zh-Hant.ts`). */
const CATALOG = /[\\/]src[\\/]lib[\\/]i18n[\\/]locales[\\/][a-z]{2}(?:-[A-Za-z0-9]+)*\.ts$/;
/** The keys they share, `src/lib/i18n/catalog-keys.ts`. */
const KEYS = /[\\/]src[\\/]lib[\\/]i18n[\\/]catalog-keys\.ts$/;
/** The loader table, `src/lib/i18n/locale-loaders.ts`. */
const LOADERS = /[\\/]src[\\/]lib[\\/]i18n[\\/]locale-loaders\.ts$/;

export interface PackCatalogsOptions {
  /**
   * When true, only `en` is bundled into `dist/`; all other catalogues are emitted as standalone
   * gzipped JSON packs under `outDir` for on-demand Hub download/installation.
   */
  onDemand?: boolean;
  /** Output directory for standalone packs when `onDemand` is true. */
  outDir?: string;
}

/** Deterministic 12-hex SHA-256 fingerprint of English's key tree. */
export function keysHashOf(keys: CatalogKeys): string {
  return createHash('sha256').update(JSON.stringify(keys)).digest('hex').slice(0, 12);
}

/** Gzip level 9 with zeroed mtime header bytes for reproducible builds. */
function gzipDeterministic(buf: Buffer): Buffer {
  const gz = gzipSync(buf, { level: 9 });
  if (gz.length >= 10) gz.writeUInt32LE(0, 4);
  return gz;
}

/** The default export of a module's JavaScript, which imports nothing but types. */
async function evaluate(code: string): Promise<Catalog> {
  const url = `data:text/javascript;base64,${Buffer.from(code, 'utf8').toString('base64')}`;
  return ((await import(url)) as { default: Catalog }).default;
}

/**
 * Ships each catalogue as its messages along English's keys, and those keys once, in
 * `catalog-keys.ts` (src/lib/i18n/catalog-pack.ts): a catalogue module still exports the
 * catalogue, rebuilt when it loads, without importing English. A key English does not have stops
 * the build; a key the translation lacks gets English's message, with a warning. French gets its
 * no-break spaces here (`withFrenchSpaces`). Runs once TypeScript is stripped, on the module's own
 * code.
 *
 * When `onDemand` is enabled (`HARMONY_ON_DEMAND_LOCALES=1`), non-English loaders are omitted from
 * the JS bundle and emitted as standalone verified JSON.gz packs in `dist-locales/` (outside
 * `dist/`, so they are never placed on the Hub's `/cache/www/app` flash partition).
 */
export function packCatalogs(options: PackCatalogsOptions = {}): Plugin {
  const onDemand = options.onDemand ?? process.env.HARMONY_ON_DEMAND_LOCALES === '1';
  const configuredOutDir = options.outDir;

  /** English as last read: the file is read on each transform, evaluated when it changed. */
  let english: { source: string; catalog: Promise<Catalog> } | undefined;
  let rootDir = process.cwd();
  let isBuild = false;

  async function loadEnglish(file: string): Promise<Catalog> {
    const source = await readFile(file, 'utf8');
    if (english?.source !== source) {
      const catalog = transformWithOxc(source, file, { lang: 'ts' }).then(({ code }) =>
        evaluate(code),
      );
      english = { source, catalog };
    }
    return english.catalog;
  }

  async function loadEnglishKeys(
    englishFile: string,
  ): Promise<{ keys: CatalogKeys; hash: string }> {
    const keys = keysOf(await loadEnglish(englishFile));
    return { keys, hash: keysHashOf(keys) };
  }

  async function emitOnDemandPacks(): Promise<void> {
    const localesDir = join(rootDir, 'src', 'lib', 'i18n', 'locales');
    const englishFile = join(localesDir, 'en.ts');
    const outDir = configuredOutDir ?? resolve(rootDir, 'dist-locales');
    const enCatalog = await loadEnglish(englishFile);
    const keys = keysOf(enCatalog);
    const keysHash = keysHashOf(keys);

    await rm(outDir, { recursive: true, force: true });
    await mkdir(outDir, { recursive: true });

    const files = (await readdir(localesDir))
      .filter((name) => /^[a-z]{2}(?:-[A-Za-z0-9]+)*\.ts$/.test(name) && name !== 'en.ts')
      .sort();

    const index: Record<string, { file: string; size: number; sha256: string }> = {};
    for (const file of files) {
      const code = file.slice(0, -'.ts'.length);
      const source = await readFile(join(localesDir, file), 'utf8');
      const stripped = await transformWithOxc(source, join(localesDir, file), { lang: 'ts' });
      const { messages, missing, extra } = packMessages(enCatalog, await evaluate(stripped.code));
      if (extra.length > 0) {
        throw new Error(
          `${file}: keys English does not have, or not as a message: ${extra.join(', ')}`,
        );
      }
      if (missing.length > 0) {
        console.warn(`${file}: missing, shown in English: ${missing.join(', ')}`);
      }
      const shipped = code === 'fr' ? messages.map(withFrenchSpaces) : messages;
      const json = JSON.stringify({ code, keysHash, messages: shipped });
      const gz = gzipDeterministic(Buffer.from(json, 'utf8'));
      const outName = `${code}.json.gz`;
      await writeFile(join(outDir, outName), gz);
      const sha256 = createHash('sha256').update(gz).digest('hex');
      index[code] = { file: outName, size: gz.byteLength, sha256 };
    }

    await writeFile(
      join(outDir, 'index.json'),
      `${JSON.stringify({ keysHash, locales: index }, null, 2)}\n`,
      'utf8',
    );
  }

  return {
    name: 'harmony-ng:pack-catalogs',
    enforce: 'post',
    async config(userConfig, env) {
      isBuild = env.command === 'build';
      const baseRoot = userConfig.root ? resolve(userConfig.root) : process.cwd();
      const englishFile = join(baseRoot, 'src', 'lib', 'i18n', 'locales', 'en.ts');
      let hash = '';
      try {
        hash = (await loadEnglishKeys(englishFile)).hash;
      } catch {
        // Fixture/unit tests may invoke transform() directly without running config().
      }
      return {
        define: {
          __ON_DEMAND_LOCALES__: JSON.stringify(onDemand && isBuild),
          __CATALOG_KEYS_HASH__: JSON.stringify(hash),
        },
      };
    },
    configResolved(config) {
      rootDir = config.root;
      isBuild = config.command === 'build';
    },
    async transform(code, id) {
      if (KEYS.test(id)) {
        const englishFile = join(dirname(id), 'locales', 'en.ts');
        this.addWatchFile(englishFile);
        const { keys } = await loadEnglishKeys(englishFile);
        return { code: `export default ${JSON.stringify(keys)};`, map: null };
      }
      if (LOADERS.test(id) && onDemand && isBuild) {
        return {
          code: [
            'export const ON_DEMAND_LOCALES = true;',
            'export function loadBundledLocale(code) {',
            "  if (code === 'en') return import('./locales/en');",
            '  return null;',
            '}',
          ].join('\n'),
          map: null,
        };
      }
      if (!CATALOG.test(id)) return null;
      const file = basename(id);
      const englishFile = join(dirname(id), 'en.ts');
      this.addWatchFile(englishFile);
      const { messages, missing, extra } = packMessages(
        await loadEnglish(englishFile),
        await evaluate(code),
      );
      if (extra.length > 0) {
        this.error(`${file}: keys English does not have, or not as a message: ${extra.join(', ')}`);
      }
      if (missing.length > 0)
        this.warn(`${file}: missing, shown in English: ${missing.join(', ')}`);
      const shipped = file === 'fr.ts' ? messages.map(withFrenchSpaces) : messages;
      return {
        code: [
          "import keys from '../catalog-keys';",
          "import { unpackMessages } from '../catalog-pack';",
          `export default unpackMessages(keys, ${JSON.stringify(shipped)});`,
        ].join('\n'),
        map: null,
      };
    },
    async closeBundle() {
      if (onDemand && isBuild) {
        await emitOnDemandPacks();
      }
    },
  };
}
