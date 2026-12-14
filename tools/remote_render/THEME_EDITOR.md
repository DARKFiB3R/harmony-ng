# Handset Themes

The legacy Hub console includes **Settings → Handset Themes** for Harmony 950 LCD themes. The preview runs the handset renderer in WebAssembly and uses the same font and art files as the exported theme. A Hub connection supplies activity and device data, the saved home layout, and the icon library.

## Build and preview

From the repository root, with Emscripten and a host C compiler available:

```sh
bash tools/remote_render/build.sh --wasm android-app/public/assets
python3 tools/remote_render/build_theme.py --tar android-app/public/assets/themes
cd android-app
npm ci
npm run build
npm run dev -- --host 127.0.0.1
```

Open `http://127.0.0.1:5173/#themes`. To preview with an existing Hub's data, set `HARMONY_THEME_PREVIEW_HUB` to its console origin before starting Vite. That proxy supports preview reads and disables the editor's write actions. Without a Hub, the editor can use sample activities. To add the fallback stock icon archive for an offline preview, run `stage_theme_editor_assets.py` with the extracted Hub and handset release bundles.

## Presets and assets

- **Colourful**, **Monochrome**, and **High Contrast** share the existing handset layouts. The editor generates the preset artwork and renders it before export.
- **Sharp Contrast** uses `grid_style: "rounded"` for rounded tiles and an outline around the running activity.
- **Minecraft Grass** uses `grid_style: "textured"` and one native-size, 112 × 86 tile texture. The renderer supports a rounded state border, dark icon and glyph outlines, uppercase labels, and per-activity display aliases. The renderer caches the completed tiles for swipes. Aliases affect the grid display and preserve the Hub's real activity names.
- The +17% fonts use Inter 3.19.0 Medium at 14 px and SemiBold at 16⅓ px, rasterized to FAA1. The base artwork and font licences ship in the Colourful theme archive. See [vendored theme sources and licences](../../build/vendor/README.md). The Grass tile is project-supplied reference artwork prepared for the preset. Activity logo assignments come from the user's library.

The browser saves colour overrides in its theme draft. If a saved colour masks an updated preset default, reselect the preset to restore its palette.

## Deliver icons or install a theme

**Upload to Hub** stores custom PNG artwork. **Save assignment to Hub** assigns the chosen icon to an activity. **Push to Remote** starts the Hub's RF configuration sync, which includes assigned custom PNGs and can contact every active paired slot. Check delivery on the handset after the sync.

**Export theme** downloads a USTAR archive. Install a custom theme over USB and select it under **Settings → Display → Theme** on the handset. The RF settings packet can select a built-in theme by ID. Wireless installation of custom theme packages is future work.

Use a matching display runtime for the new grid styles, mixed font sizes, and custom artwork overrides. The branch starts from navigation revision `da71737` and includes its swipe handling and tile cache. Before replacing a live display runtime, verify its current hash, back up its settings, RF configuration, theme and binary, confirm enough handset storage, and stage and verify the replacement before rebooting. After reboot, check the running binary, active theme, RF mapping, sync status, and swipe behaviour. Retain the previous binary and settings for USB rollback.

## Activity button layout

In **Settings → Handset Themes**, set **Activity button layout** to preview and export the theme’s default for the activity commands page. It can use the configured button widths or fit two columns with three, four, or five visible rows. Additional buttons scroll vertically.

On the handset, **Settings → Display → Activity Buttons** cycles through **Auto**, **Widths**, **2x3**, **2x4**, and **2x5**. **Auto** follows the activity’s mapping in Harmony RF Remote, or the installed theme if the mapping uses its default. The handset saves a manual override locally.

## Opening-screen follow-up

Make the per-activity opening screen easy to find beside its on-screen buttons. The existing **Opening screen** control in the Harmony RF Remote mapping view already offers **Activity buttons first** and **Favourites or number pad first**. It uses the `channelsFirst` slot-mapping field. Reuse that field and RF configuration sync so the setting does not require a theme export or a firmware build. Keep the existing buttons, favourites, and number-pad settings when switching page order.
