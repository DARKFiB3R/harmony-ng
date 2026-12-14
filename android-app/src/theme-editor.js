import { t, tf } from './i18n.js';
import { escapeHtml } from './html_escape.js';
import { activityIconPreview, getStockIconUrl } from './app/app_icons_ui.js';
import { packTheme } from './theme-package.js';
import { monoColour, presetArtwork, presetPalette } from './theme-presets.js';
import mainLargeBitmap from './theme-fonts/main-large.faa?url&inline';
import titleLargeBitmap from './theme-fonts/title-large.faa?url&inline';
import grassTileBitmap from './theme-art/grid-tile.png?url&inline';
import './css/theme-editor.css';

function dataUrlBytes(dataUrl) {
  return Uint8Array.from(atob(dataUrl.split(',')[1]), byte => byte.charCodeAt(0));
}

const previewName = 'theme-editor';
const baseTheme = 'colourful';
const storageKey = 'harmony-handset-theme-draft';
const encoder = new TextEncoder();
const decoder = new TextDecoder();
const editors = new WeakMap();
const colourKeys = ['bg', 'card', 'text', 'accent'];
const fontFiles = ['fonts/main.faa', 'fonts/title.faa'];
const largeBitmaps = [mainLargeBitmap, titleLargeBitmap];
const largeFontPaths = { main: 'fonts/main-large.faa', title: 'fonts/title-large.faa' };
const textScreens = {
  activities: 'theme_editor_activities', activity: 'theme_editor_in_activity',
  devices: 'theme_editor_device_list', device: 'theme_editor_device_commands', settings: 'settings',
};
const screenScopes = { activities: 'activities', commands: 'activity', devices: 'devices', device: 'device', settings: 'settings' };
const homeLayouts = new Map([
  ['list', 'opt_layout_list'], ['grid', 'opt_layout_grid'], ['carousel', 'opt_layout_carousel'],
]);
const activityButtonRows = new Map([
  ['0', 'activity_button_layout_configured'], ['3', 'activity_button_layout_grid_3'],
  ['4', 'activity_button_layout_grid_4'], ['5', 'activity_button_layout_grid_5'],
]);
const sample = {
  active: '1',
  activities: [{ id: '1', name: 'Watch TV', icon: 'watchtv.png', deviceIds: ['1'] }, { id: '2', name: 'Listen to Music', icon: 'music.png' }],
  devices: [{ id: '1', name: 'TV', commands: ['PowerOn', 'VolumeUp', 'VolumeDown', 'Mute', 'Input', 'Guide'] }],
  remoteMap: { activities: { 1: { screen_buttons: ['Guide', 'Recordings', 'On Demand', 'Info', 'Audio', 'Subtitles', 'Live TV', 'Channel Up', 'Channel Down', 'Mute'].map(label => ({ label })) } } },
};

async function previewConfig(client) {
  if (!client) return sample;
  try {
    const [activities, inventory, remoteMap] = await Promise.all([
      client.getActivities(), client.getInventory(), client.getRFMapping(1),
    ]);
    if (Array.isArray(activities?.activities) && Array.isArray(inventory?.devices) && remoteMap) {
      return { activities: activities.activities, devices: inventory.devices, remoteMap, active: activities.currentId };
    }
  } catch (error) {
    console.warn('Using sample handset preview:', error);
  }
  return sample;
}

function draft() {
  try {
    return JSON.parse(localStorage.getItem(storageKey)) || {};
  } catch {
    return {};
  }
}

function downloadTheme(name, archive) {
  const url = URL.createObjectURL(archive);
  const link = document.createElement('a');
  link.href = url;
  link.download = `${name}.tar`;
  link.click();
  setTimeout(() => URL.revokeObjectURL(url), 1000);
}

export async function openThemeEditor(root, client, pickIcon) {
  if (!root) return;
  const hub = client?.baseUrl;
  const current = editors.get(root);
  if (current && current.client === client) {
    current.draw?.();
    return;
  }
  const session = { client };
  editors.set(root, session);
  root.textContent = t('theme_editor_loading');

  try {
    const preview = await import(/* @vite-ignore */ new URL(`assets/remote_preview.js?v=${__REMOTE_RENDERER_VERSION__}`, document.baseURI).href);
    const [module, data, remoteSettings] = await Promise.all([
      preview.loadThemeEditorRenderer(hub),
      previewConfig(client),
      client?.request('/api/rf/remote-config?slot=1').catch(() => null),
    ]);
    if (!await preview.loadTheme(module, baseTheme)) throw new Error('Colourful theme is missing');
    if (editors.get(root) !== session) return;

    const baseFiles = preview.themeFiles(module, baseTheme);
    const base = JSON.parse(decoder.decode(baseFiles.get('theme.json')));
    const handsetLayout = homeLayouts.has(remoteSettings?.layout) ? remoteSettings.layout : null;
    const defaultLayout = homeLayouts.has(base.layout) ? base.layout : 'list';
    const matchedLayout = handsetLayout || defaultLayout;
    const enlarged = new Map(fontFiles.map((path, index) => [path, dataUrlBytes(largeBitmaps[index])]));
    const grassFiles = new Map([...baseFiles,
      ['grid/tile.png', dataUrlBytes(grassTileBitmap)],
    ]);
    const previewThemes = new Map([['colourful', baseFiles], ['sharp', baseFiles], ['grass', grassFiles]]);
    const jobs = new Map();
    let stock;
    let custom = new Map();
    let activityArtwork = new Map();
    const selectedIcons = new Map();
    let artworkRevision = 0;
    let artworkLoad = 0;
    let loadingArtwork = false;
    const themeName = preset => `${previewName}-${preset}`;
    const presets = new Map([
      ['colourful', 'Colourful'],
      ['mono', t('theme_editor_monochrome')],
      ['contrast', t('theme_editor_high_contrast')],
      ['sharp', t('theme_editor_sharp_contrast')],
      ['grass', t('theme_editor_minecraft_grass')],
    ]);
    preview.writeThemeArtwork(module, themeName('colourful'), baseFiles);
    preview.writeThemeArtwork(module, themeName('sharp'), baseFiles);
    preview.writeThemeArtwork(module, themeName('grass'), grassFiles);

    root.innerHTML = `
      <div class="handset-theme-layout">
        <form class="card handset-theme-controls">
          <label>${t('theme_editor_name')}<input class="form-control" name="themeName" maxlength="23" required pattern="[A-Za-z0-9][A-Za-z0-9 _\\x2D]{0,22}"></label>
          <fieldset class="handset-theme-sizes"><legend>${t('theme_editor_text_size')}</legend>
            ${Object.entries(textScreens).map(([scope, label]) => `
              <label><span id="handset-size-${scope}">${escapeHtml(t(label))}</span>
                <select aria-labelledby="handset-size-${scope}" class="form-control" name="size-${scope}" data-text-scope="${scope}">
                  <option value="standard">${t('theme_editor_standard')}</option>
                  <option value="large">${t('theme_editor_large')}</option>
                </select>
              </label>`).join('')}
          </fieldset>
          <label><span id="handset-theme-layout">${t('home_layout_lbl')}</span><select aria-labelledby="handset-theme-layout" class="form-control" name="layout"></select></label>
          <label><span>${t('activity_button_layout')}</span>
            <select class="form-control" name="activityButtonRows" aria-describedby="handset-theme-button-layout-help"></select>
            <span class="help" id="handset-theme-button-layout-help">${t('theme_editor_activity_button_layout_help')}</span>
          </label>
          <label><span id="handset-theme-palette">${t('theme_editor_palette')}</span><select aria-labelledby="handset-theme-palette" class="form-control" name="palette"></select></label>
          <div class="handset-theme-colours">
            ${colourKeys.map(key => `<label>${t(`theme_editor_colour_${key}`)}<input type="color" name="${key}"></label>`).join('')}
          </div>
          <fieldset class="handset-theme-activity-icons">
            <legend>${t('theme_editor_activity_icons')}</legend>
            <label>${t('activity_context')}<select class="form-control" name="logoActivity"></select></label>
            <div class="handset-logo-selection">
              <img width="40" height="40" alt="" hidden>
              <button class="btn btn-secondary" type="button" data-choose-logo>${t('theme_editor_choose_icon')}</button>
              <button class="btn btn-primary" type="button" data-save-logo>${t('theme_editor_save_icon')}</button>
            </div>
            <p class="help" data-icon-instructions></p>
            <button class="btn btn-secondary" data-sync-logos type="button">${t('push_to_remote')}</button>
            <p class="help" role="status" data-logo-status></p>
          </fieldset>
          <label data-theme-custom hidden>${t('theme_editor_custom_icons')}
            <input class="form-control" type="file" name="customIcons" multiple accept=".png,image/png">
          </label>
          <div class="handset-theme-actions"><button class="btn btn-primary" type="submit">${t('theme_editor_export')}</button></div>
          <p class="help">${t('theme_editor_export_help')}</p>
          <p class="help" role="status" data-theme-status></p>
        </form>
        <div class="card handset-theme-preview">
          <label><span id="handset-theme-screen">${t('preview')}</span><select aria-labelledby="handset-theme-screen" class="form-control" name="screen">
            <option value="activities">${t('theme_editor_activities')}</option>
            <option value="commands">${t('theme_editor_in_activity')}</option>
            <option value="devices">${t('theme_editor_device_list')}</option>
            <option value="device">${t('theme_editor_device_commands')}</option>
            <option value="settings">${t('settings')}</option>
          </select></label>
          <label data-theme-activity hidden><span id="handset-theme-activity">${t('activity_context')}</span><select aria-labelledby="handset-theme-activity" class="form-control" name="activity"></select></label>
          <label data-theme-device hidden><span id="handset-theme-device">${t('device_context_lbl')}</span><select aria-labelledby="handset-theme-device" class="form-control" name="device"></select></label>
          <canvas width="240" height="320" aria-label="${t('theme_editor_lcd')}"></canvas>
          <label class="handset-theme-pixels"><input type="checkbox" name="lcdPixels">${t('theme_editor_lcd_pixels')}</label>
          <p class="help" data-theme-preview-hint>${t('theme_editor_preview_hint')}</p>
          <p class="help">${t(data === sample ? 'theme_editor_sample' : 'theme_editor_slot')}</p>
        </div>
      </div>`;

    const form = root.querySelector('form');
    const field = name => form.elements.namedItem(name);
    const autoLayout = tf(handsetLayout ? 'theme_editor_layout_handset' : 'theme_editor_layout_default',
      { layout: t(homeLayouts.get(matchedLayout)) });
    field('layout').append(new Option(autoLayout, 'auto'),
      ...Array.from(homeLayouts, ([value, key]) => new Option(t(key), value)));
    field('activityButtonRows').append(...Array.from(activityButtonRows, ([rows, key]) => new Option(t(key), rows)));
    field('palette').append(...Array.from(presets, ([value, label]) => new Option(label, value)));
    const screen = root.querySelector('[name="screen"]');
    const activity = root.querySelector('[name="activity"]');
    const device = root.querySelector('[name="device"]');
    const canvas = root.querySelector('canvas');
    const lcdPixels = root.querySelector('[name="lcdPixels"]');
    const status = root.querySelector('[data-theme-status]');
    const exportButton = form.querySelector('[type="submit"]');
    const logoActivity = field('logoActivity');
    const logo = form.querySelector('.handset-logo-selection img');
    const chooseLogo = form.querySelector('[data-choose-logo]');
    const saveLogo = form.querySelector('[data-save-logo]');
    const syncLogos = form.querySelector('[data-sync-logos]');
    const logoStatus = form.querySelector('[data-logo-status]');
    const writable = data !== sample && !__LOCAL_THEME_PREVIEW__ && pickIcon;
    form.querySelector('[data-icon-instructions]').textContent = t(writable ? 'theme_editor_icon_steps' : 'theme_editor_read_only');
    let savingLogo = false;
    for (const item of data.activities.filter(item => String(item.id) !== '-1').slice(0, 16)) {
      activity.add(new Option(item.name || item.label || item.id, item.id));
      logoActivity.add(new Option(item.name || item.label || item.id, item.id));
    }
    if (Array.from(activity.options).some(option => option.value === String(data.active))) {
      activity.value = String(data.active);
      logoActivity.value = activity.value;
    }
    for (const item of (data.devices || []).filter(item => item.id != null && (item.name || item.Name)).slice(0, 32)) {
      device.add(new Option(item.name || item.Name, item.id));
    }
    screen.querySelector('[value="device"]').disabled = device.options.length === 0;
    const saved = draft();
    field('themeName').value = typeof saved.name === 'string' ? saved.name.slice(0, 23) : 'My Harmony';
    for (const scope of Object.keys(textScreens)) {
      field(`size-${scope}`).value = (saved.sizes?.[scope] ?? saved.size) === 'large' ? 'large' : 'standard';
    }
    // Old drafts saved List even when the layout control was never changed.
    const layoutChoice = saved.layoutChoice ?? (['grid', 'carousel'].includes(saved.layout) ? saved.layout : 'auto');
    field('layout').value = homeLayouts.has(layoutChoice) ? layoutChoice : 'auto';
    const savedRows = String(saved.activityButtonRows ?? base.activity_button_rows ?? '0');
    field('activityButtonRows').value = activityButtonRows.has(savedRows) ? savedRows : '0';
    field('palette').value = presets.has(saved.palette) ? saved.palette : 'colourful';
    const palette = () => presetPalette(base.palette, field('palette').value);
    function setColours(colours) {
      const defaults = palette();
      for (const key of colourKeys) {
        const colour = /^#[0-9a-f]{6}$/i.test(colours?.[key]) ? colours[key] : defaults[key];
        field(key).value = field('palette').value === 'mono' ? monoColour(colour) : colour;
      }
    }
    setColours(saved.colours);

    const readDraft = () => ({
      name: field('themeName').value.trim(), layoutChoice: field('layout').value,
      activityButtonRows: Number(field('activityButtonRows').value),
      sizes: Object.fromEntries(Object.keys(textScreens).map(scope => [scope, field(`size-${scope}`).value])),
      palette: field('palette').value, colours: Object.fromEntries(colourKeys.map(key => [key, field(key).value])),
    });
    const themeJson = (state, largeScreens = []) => encoder.encode(JSON.stringify({ ...base, name: state.name,
      layout: state.layoutChoice === 'auto' ? matchedLayout : state.layoutChoice,
      activity_button_rows: state.activityButtonRows,
      palette: { ...presetPalette(base.palette, state.palette), ...state.colours },
      ...(state.palette === 'mono' ? { line_art: '#f5f5f5' } : {}),
      ...(state.palette === 'contrast' ? { line_art: '#ffffff' } : {}),
      ...(state.palette === 'sharp' ? { grid_style: 'rounded', line_art: '#ffffff' } : {}),
      ...(state.palette === 'grass' ? {
        grid_style: 'textured', line_art: '#ffffff', wallpaper: 'none',
        grid_art_outline: true,
        grid_uppercase: true,
        grid_labels: Object.fromEntries(data.activities.flatMap(item => {
          const name = (item.name || item.label || '').trim().toLowerCase();
          const label = name === 'nintendo switch' ? 'SWITCH' : name === 'chromecast audio' ? 'CHROMCAST' : '';
          return label ? [[preview.remoteActivityId(item.id), label]] : [];
        })),
        grid_wide_icons: data.activities.filter(item => {
          const icon = selectedIcons.get(String(item.id)) || item.icon || item.Icon || '';
          return /^(?:custom_virgin_media_red|shield)(?:\.png)?$/i.test(icon);
        }).map(item => preview.remoteActivityId(item.id)),
      } : {}),
      ...(largeScreens.length ? { fonts_large: largeFontPaths, large_text: largeScreens } : {}),
    }, null, 2) + '\n');
    function themeFonts(state) {
      const largeScreens = Object.keys(state.sizes).filter(scope => state.sizes[scope] === 'large');
      const allLarge = largeScreens.length === Object.keys(textScreens).length;
      const mixed = largeScreens.length > 0 && !allLarge;
      const files = new Map(fontFiles.map(path => [path, (allLarge ? enlarged : baseFiles).get(path)]));
      if (mixed) {
        files.set(largeFontPaths.main, enlarged.get(fontFiles[0]));
        files.set(largeFontPaths.title, enlarged.get(fontFiles[1]));
      }
      return { files, manifest: themeJson(state, mixed ? largeScreens : []), mixed };
    }

    let frame = null;
    const previewSizes = new Map();
    let drawnArtworkRevision = -1;
    function draw() {
      frame = null;
      if (editors.get(root) !== session || !root.closest('.view-panel.active')) return;
      const state = readDraft();
      if (!previewThemes.has(state.palette)) return;
      const name = themeName(state.palette);
      const themePath = `/data/themes/${name}`;
      const fonts = themeFonts(state);
      const sizes = Object.values(state.sizes).join(',');
      if (sizes !== previewSizes.get(name)) {
        for (const [path, bytes] of fonts.files) preview.writeFile(module, `${themePath}/${path}`, bytes);
        previewSizes.set(name, sizes);
      }
      preview.writeFile(module, `${themePath}/theme.json`, fonts.manifest);
      root.querySelector('[data-theme-activity]').hidden = screen.value !== 'commands';
      root.querySelector('[data-theme-device]').hidden = screen.value !== 'device';
      const opensPreview = screen.value === 'activities' || screen.value === 'devices';
      root.querySelector('[data-theme-preview-hint]').hidden = !opensPreview;
      canvas.classList.toggle('handset-theme-clickable', opensPreview);
      if (drawnArtworkRevision !== artworkRevision) {
        preview.clearCustomIcons(module);
        for (const [path, bytes] of [...custom, ...activityArtwork]) {
          preview.writeFile(module, `/data/assets/custom/${path}`, bytes);
        }
        drawnArtworkRevision = artworkRevision;
      }
      // The renderer caps total command entries. Send the selected activity first for its preview.
      const savedEntry = data.remoteMap?.activities?.[activity.value];
      const entry = savedEntry ? { ...savedEntry } : null;
      // Preview the layout the theme exports, even if this activity has a mapping override.
      if (entry) delete entry.screenButtonLayout;
      preview.writeRemoteConfig(module, {
        ...data,
        activities: data.activities.map(item => selectedIcons.has(String(item.id))
          ? { ...item, icon: selectedIcons.get(String(item.id)) } : item),
        remoteMap: { ...data.remoteMap, activities: entry ? { [activity.value]: entry } : {} },
      });
      const active = screen.value === 'commands' ? activity.value : String(data.active ?? '-1');
      const selectedIndex = screen.value === 'activities' ? logoActivity.selectedIndex
        : screen.value === 'device' ? device.selectedIndex : 0;
      preview.render(module, canvas, {
        theme: name, view: screen.value, select: Math.max(0, selectedIndex),
        active: active && active !== '-1' ? preview.remoteActivityId(active) : '',
      });
    }

    function schedule() {
      if (frame === null) frame = requestAnimationFrame(draw);
    }

    async function preparePalette() {
      const preset = field('palette').value;
      const recoloursIcons = preset === 'mono' || preset === 'contrast';
      root.querySelector('[data-theme-custom]').hidden = !recoloursIcons;
      status.textContent = '';
      exportButton.disabled = !previewThemes.has(preset);
      if (exportButton.disabled) {
        status.textContent = t('theme_editor_preparing_icons');
        try {
          stock ??= preview.stockIconFiles(module);
          if (!jobs.has(preset)) {
            const revision = artworkRevision;
            const icons = new Map([...custom, ...activityArtwork]);
            jobs.set(preset, presetArtwork(baseFiles, stock, icons, preset).then(files => {
              if (revision !== artworkRevision) return;
              previewThemes.set(preset, files);
              preview.writeThemeArtwork(module, themeName(preset), files);
            }));
          }
          const job = jobs.get(preset);
          try {
            await job;
          } catch (error) {
            if (jobs.get(preset) !== job) return;
            jobs.delete(preset);
            throw error;
          }
          if (jobs.get(preset) !== job) return;
        } catch (error) {
          if (field('palette').value === preset) status.textContent = t('theme_editor_icon_processing_error');
          console.error(error);
          return;
        }
        if (editors.get(root) !== session || field('palette').value !== preset) return;
        exportButton.disabled = loadingArtwork;
      }
      if (recoloursIcons && stock?.size === 0) {
        status.textContent = t('theme_editor_stock_icons_missing');
      } else status.textContent = '';
      schedule();
    }

    function invalidateArtwork() {
      artworkRevision++;
      for (const preset of ['mono', 'contrast']) {
        jobs.delete(preset);
        previewThemes.delete(preset);
        preview.clearCustomIcons(module, themeName(preset));
      }
    }

    function currentLogo() {
      return data.activities.find(item => String(item.id) === logoActivity.value);
    }

    function updateLogoControls() {
      const item = currentLogo();
      const icon = selectedIcons.get(logoActivity.value) || item?.icon || item?.Icon;
      const url = icon && getStockIconUrl(activityIconPreview(icon) || icon);
      logo.hidden = !url;
      if (url) logo.src = url;
      else logo.removeAttribute('src');
      chooseLogo.disabled = !writable || !item || savingLogo;
      saveLogo.disabled = !writable || !selectedIcons.has(logoActivity.value) || savingLogo;
      syncLogos.disabled = !writable || savingLogo;
    }

    async function loadActivityArtwork() {
      const load = ++artworkLoad;
      loadingArtwork = true;
      exportButton.disabled = true;
      const entries = await Promise.all(data.activities.map(async item => {
        const id = String(item.id);
        const icon = selectedIcons.get(id) || item.icon || item.Icon || '';
        const filename = String(icon).split('/').pop();
        const remoteId = preview.remoteActivityId(id);
        if (id === '-1' || !/^[a-z0-9_-]+$/i.test(remoteId) || !/^(?:custom_|activity_)[a-z0-9_-]+(?:\.png)?$/i.test(filename)) return null;
        try {
          const response = await fetch(`${client.baseUrl}/assets/icons/${encodeURIComponent(filename.replace(/(?:\.png)?$/i, '.png'))}`,
            { cache: 'no-cache', headers: client.getHeaders() });
          if (!response.ok || !response.headers.get('content-type')?.includes('image/png')) throw new Error(response.status);
          const png = await response.blob();
          const image = await createImageBitmap(png);
          image.close();
          return [`activity_${remoteId}.png`, new Uint8Array(await png.arrayBuffer())];
        } catch (error) {
          console.warn('Unable to load activity icon artwork', filename, error);
          return false;
        }
      }));
      if (load !== artworkLoad || editors.get(root) !== session) return;
      activityArtwork = new Map(entries.filter(entry => entry));
      invalidateArtwork();
      loadingArtwork = false;
      if (entries.includes(false)) logoStatus.textContent = t('theme_editor_icon_unavailable');
      await preparePalette();
    }

    chooseLogo.addEventListener('click', () => {
      const item = currentLogo();
      if (!item || savingLogo) return;
      const id = String(item.id);
      pickIcon(selectedIcons.get(id) || item.icon || '', async icon => {
        if (icon === item.icon) selectedIcons.delete(id);
        else selectedIcons.set(id, icon);
        updateLogoControls();
        screen.value = 'activities';
        logoStatus.textContent = '';
        await loadActivityArtwork();
      });
    });
    saveLogo.addEventListener('click', async () => {
      const id = logoActivity.value;
      const icon = selectedIcons.get(id);
      if (!icon || savingLogo) return;
      savingLogo = true;
      updateLogoControls();
      try {
        const latest = (await client.getActivities()).activities?.find(item => String(item.id) === id);
        if (!latest) throw new Error('Activity no longer exists');
        const saved = await client.saveActivity({ ...latest, icon });
        if (saved?.ok === false) throw new Error('Activity save failed');
        Object.assign(data.activities.find(item => String(item.id) === id), latest, { icon });
        selectedIcons.delete(id);
        logoStatus.textContent = t('theme_editor_icon_saved');
      } catch (error) {
        logoStatus.textContent = t('theme_editor_icon_save_failed');
        console.error(error);
      } finally {
        savingLogo = false;
        updateLogoControls();
      }
    });
    syncLogos.addEventListener('click', async () => {
      savingLogo = true;
      updateLogoControls();
      try {
        await client.pushRfConfig();
        logoStatus.textContent = t('theme_editor_sync_started');
      } catch (error) {
        logoStatus.textContent = t('theme_editor_sync_failed');
        console.error(error);
      } finally {
        savingLogo = false;
        updateLogoControls();
      }
    });
    logoActivity.addEventListener('change', () => {
      screen.value = 'activities';
      updateLogoControls();
      schedule();
    });
    updateLogoControls();

    session.draw = schedule;
    form.addEventListener('input', event => {
      if (event.target.type === 'file') return;
      if (event.target === field('palette')) {
        const preset = field('palette').value;
        if (preset === 'sharp' || preset === 'grass') {
          if (field('themeName').value === 'My Harmony') {
            field('themeName').value = t(preset === 'grass' ? 'theme_editor_minecraft_grass' : 'theme_editor_sharp_contrast');
          }
          const choice = field('layout').value;
          if (choice !== 'grid' && (choice !== 'auto' || matchedLayout !== 'grid')) field('layout').value = 'grid';
          screen.value = 'activities';
        }
        setColours();
        preparePalette();
      }
      if (field('palette').value === 'mono' && event.target.type === 'color') {
        event.target.value = monoColour(event.target.value);
      }
      if (event.target === field('activityButtonRows') && !screen.querySelector('[value="commands"]').disabled) {
        screen.value = 'commands';
      }
      const scope = event.target.dataset.textScope;
      if (scope && scope !== screenScopes[screen.value]) {
        const next = scope === 'activity' ? 'commands' : scope;
        if (!screen.querySelector(`[value="${next}"]`).disabled) screen.value = next;
      }
      try {
        localStorage.setItem(storageKey, JSON.stringify(readDraft()));
      } catch {
        status.textContent = t('theme_editor_storage_error');
      }
      schedule();
    });
    const customInput = field('customIcons');
    customInput.addEventListener('change', async () => {
      const selected = Array.from(customInput.files);
      if (selected.some(file => !/^[a-z0-9_-]+[.]png$/i.test(file.name))) {
        status.textContent = t('theme_editor_custom_error');
        return;
      }
      exportButton.disabled = true;
      try {
        const originals = await Promise.all(selected.map(async file => [file.name, new Uint8Array(await file.arrayBuffer())]));
        if (selected.some((file, i) => customInput.files[i] !== file) || selected.length !== customInput.files.length) return;
        for (const [, bytes] of originals) {
          const image = await createImageBitmap(new Blob([bytes], { type: 'image/png' }));
          image.close();
        }
        if (selected.some((file, i) => customInput.files[i] !== file) || selected.length !== customInput.files.length) return;
        custom = new Map(originals);
        invalidateArtwork();
        preparePalette();
      } catch (error) {
        status.textContent = t('theme_editor_custom_error');
        exportButton.disabled = !previewThemes.has(field('palette').value);
        console.error(error);
      }
    });
    screen.addEventListener('change', schedule);
    activity.addEventListener('change', schedule);
    device.addEventListener('change', schedule);
    lcdPixels.addEventListener('change', () => canvas.classList.toggle('handset-theme-pixelated', lcdPixels.checked));
    canvas.addEventListener('click', event => {
      if (screen.value !== 'activities' && screen.value !== 'devices') return;
      const bounds = canvas.getBoundingClientRect();
      const hit = preview.hitTest(module, (event.clientX - bounds.left) * canvas.width / bounds.width,
        (event.clientY - bounds.top) * canvas.height / bounds.height);
      const clicked = Array.from(activity.options).find(option => preview.remoteActivityId(option.value) === hit?.activity);
      if (clicked) {
        activity.value = clicked.value;
        screen.value = 'commands';
      } else if (hit?.device >= 0 && hit.device < device.options.length) {
        device.selectedIndex = hit.device;
        screen.value = 'device';
      } else return;
      schedule();
    });
    form.addEventListener('submit', event => {
      event.preventDefault();
      const state = readDraft();
      const id = `theme-${state.name.toLowerCase().replace(/[^a-z0-9]+/g, '-').replace(/-$/, '')}`;
      try {
        const artwork = previewThemes.get(state.palette);
        if (!artwork) return;
        const fonts = themeFonts(state);
        const files = new Map([...artwork, ...fonts.files, ['theme.json', fonts.manifest]]);
        downloadTheme(id, packTheme(id, files));
        status.textContent = t(state.activityButtonRows || fonts.mixed || state.palette === 'sharp' || state.palette === 'grass' || (state.palette !== 'colourful' && (custom.size || activityArtwork.size))
          ? 'theme_editor_exported_runtime' : 'theme_editor_exported');
      } catch (error) {
        status.textContent = t('theme_editor_export_error');
        console.error(error);
      }
    });
    await loadActivityArtwork();
  } catch (error) {
    if (editors.get(root) !== session) return;
    editors.delete(root);
    root.textContent = t('theme_editor_unavailable');
    console.error(error);
  }
}
