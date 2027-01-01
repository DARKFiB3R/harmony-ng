import type { Catalog } from './locales/en';

/**
 * Bundled dynamic imports for every catalogue. In Hub on-demand builds (`HARMONY_ON_DEMAND_LOCALES=1`),
 * `packCatalogs()` replaces this module so only `en` is bundled and all other languages are fetched
 * from the Hub's `/api/locales/<code>` endpoint after being installed.
 */
export const ON_DEMAND_LOCALES = false;

const bundled: Readonly<Record<string, () => Promise<{ default: Catalog }>>> = {
  en: () => import('./locales/en'),
  de: () => import('./locales/de'),
  es: () => import('./locales/es'),
  fr: () => import('./locales/fr'),
  it: () => import('./locales/it'),
  nl: () => import('./locales/nl'),
  nb: () => import('./locales/nb'),
  nn: () => import('./locales/nn'),
};

export function loadBundledLocale(code: string): Promise<{ default: Catalog }> | null {
  const loader = Object.hasOwn(bundled, code) ? bundled[code] : undefined;
  return loader ? loader() : null;
}
