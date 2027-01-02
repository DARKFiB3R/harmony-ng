/// <reference types="svelte" />
/// <reference types="vite/client" />

/** The release the app was built from (the repository's VERSION file), set by vite.config.ts. */
declare const __APP_VERSION__: string;

/** A hash of the remote screen renderer files in public/assets, set by vite.config.ts. */
declare const __REMOTE_RENDERER_VERSION__: string;

/** True when Hub on-demand locale mode is enabled (`HARMONY_ON_DEMAND_LOCALES=1`). */
declare const __ON_DEMAND_LOCALES__: boolean;

/** Short SHA-256 fingerprint of English's translation key tree, set by packCatalogs(). */
declare const __CATALOG_KEYS_HASH__: string;
