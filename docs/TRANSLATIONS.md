# Translating the web app

The web app (`app/ui`, served by the Hub at `/app/`) shows its texts in English, German, French,
Dutch, Spanish, Italian and Norwegian (Bokmål and Nynorsk). This page is for translators and for
contributors who add or change a text.

| UI | Language files | Look-up function |
|---|---|---|
| Web app (served by the Hub at `/app/`) | `app/ui/src/lib/i18n/locales/<lang>.ts` | `t()` in `app/ui/src/lib/i18n/index.svelte.ts` |

`<lang>` is `en`, `de`, `fr`, `nl`, `es`, `it`, `nb` or `nn`. Each catalogue is a TypeScript
module with nested keys (`nav.settings`) and plural forms (`{ one, other }`), typed by the English
one, and [`app/ui/src/lib/i18n/README.md`](../app/ui/src/lib/i18n/README.md) describes it. English
is the reference: every key in it must exist in the other files.

## How keys work

Texts the UI shows go through a key instead of being written into the code.

- `t('scan_failed_error', { error: e.message })`. The second argument fills the `{placeholders}`;
  there is no fallback text, as the key must exist.
- Placeholders are filled in one pass: a value goes in as typed, also when it holds `$&` or another
  `{placeholder}`.
- A language change redraws the open page so texts update immediately.

Rules for texts:

- Keys are lower case with underscores, named after what the text is (`confirm_reboot`,
  `wifi_password`). Reuse an existing key when the English text is the same and means the same.
- One key per sentence. Values go in as `{name}` placeholders, never by gluing translated pieces
  together, so each language can put them where its grammar wants them. A translation must keep
  every placeholder of the English text, as many times, and add none.
- No HTML in texts; markup and emoji stay in the code around the call.
- Not translated: brand and product names (Harmony, Logitech, Home Assistant), protocol and
  technical names (MQTT, IR, RF, Bluetooth, Wi-Fi, Pronto), button and command codes (`PowerOff`,
  `VolumeUp`), key legends printed on a remote ("DEVICES", "Menu" on the Harmony remote), units
  (MB, KB, ms), code samples, and names that are stored on the Hub (a default token or activity
  name).
- German uses "Sie", French "vous", Dutch "u", Spanish "tú", Italian the informal imperative
  ("Seleziona"), Bokmål and Nynorsk "du" and the imperative ("Velg", "Vel"). Use the terms the
  file already uses for the same thing (device, activity, remote, slot).
- French: type normal spaces inside « » and before `:`, `;`, `?` and `!`. The build makes them
  no-break spaces (`withFrenchSpaces` in `app/ui/src/lib/i18n/catalog-pack.ts`).

## Machine translations still to check

Many texts were first translated by machine. Machine-translated keys are listed in
`app/ui/src/lib/i18n/machine-translated.json`, one list per language:

```json
{
  "about": "...",
  "de": ["scan_failed_error", "..."],
  "fr": ["..."]
}
```

To check a language: open the list for it, check (and correct) each text in `<lang>.ts`, then
remove the checked keys from that language's list. A key still in the list means "machine
translated, not yet checked by a person". When you add a new text and translate it yourself without
being a fluent speaker, add its key to the lists of the languages you did not check.

## Checking

```bash
(cd app/ui && npm run i18n:check)
```

The checker compares every catalogue with English (keys, placeholders, plural forms) and checks
`machine-translated.json`; the App UI workflow runs it. `npm run check` also fails on a missing or
extra key, through the catalogue types.

## Adding a language

Add `locales/<code>.ts` typed as `Catalog`, add the code to `Locale`, `LOCALES` in
`app/ui/src/lib/i18n/index.svelte.ts`, add its dynamic import to
`app/ui/src/lib/i18n/locale-loaders.ts`, add it to `LOCALES` in `app/ui/scripts/i18n-check.mjs`,
and add a list in `app/ui/src/lib/i18n/machine-translated.json` (see its README).
`pack-catalogs.ts` supports BCP 47 filenames with subtags (for example `zh-Hant.ts` or `pt-BR.ts`).
Hub builds (`build/build_webui.py`) set `HARMONY_ON_DEMAND_LOCALES=1` so only English is bundled on
flash and all other languages are emitted as standalone `locales/<code>.json.gz` packs signed in the
OTA manifest and installed on request via `/api/locales/<code>/install` (or uploaded offline via
`PUT /api/locales/<code>`). When the app starts for an administrator and the Hub has no pack of this
version for the device's language, the app installs it. `build/deploy_hub.py` refreshes the packs the
Hub has, or installs all of them on a Hub that never had any. The release bundle holds them in `locales/`.
