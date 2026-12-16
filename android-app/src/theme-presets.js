const highContrast = {
  bg: '#000000', card: '#101010', card_sel: '#233039', card_border: '#797979',
  divider: '#8d8d8d', outline: '#9c9c9c', text: '#ffffff', text_muted: '#dddddd',
  on_accent: '#000000', accent: '#7ceaff', success: '#91ffb0', danger: '#ffacaa',
  danger_dim: '#432022', warning: '#ffe08a', warning_bg: '#382900', info: '#afdcff',
  header: '#000000', status_bg: '#000000', icon_well: '#101010', icon_well_sel: '#233039',
  icon_well_border: '#929292', icon_outline: '#b8b8b8',
};

const sharpContrast = {
  bg: '#000000', card: '#151b26', card_sel: '#062b19', card_border: '#f5f7ff',
  divider: '#2a3040', outline: '#f5f7ff', text: '#ffffff', text_muted: '#ebeff9',
  accent: '#27c8f5', success: '#28ff63', header: '#000000', status_bg: '#000000',
  icon_well: '#151b26', icon_well_sel: '#062b19',
};

/* Minecraft Grass: a textured grid (grid_style "textured") draws a grass/dirt tile under each
   activity, so card/card_sel go unused there. success is reused as the running tile's warm
   amber edge, the same role RGB_GREEN plays for the Sharp Contrast rounded grid. The tile's own
   outline and bevel are baked into grid-tile[-active].png; card_border/divider/outline are
   unused by the grid itself now but still cover list/device/settings screens. */
const minecraftGrass = {
  bg: '#525352', card: '#3a332c', card_sel: '#3a332c', card_border: '#0f0f0f',
  divider: '#8c8c8c', outline: '#3a3a3a', text: '#ffffff', text_muted: '#ead9bf',
  accent: '#49c9e0', success: '#f2a93b', header: '#525352', status_bg: '#525352',
  icon_well: '#3a332c', icon_well_sel: '#3a332c',
};

export function monoColour(colour) {
  const [r, g, b] = colour.slice(1).match(/../g).map(value => parseInt(value, 16));
  const grey = Math.round(r * 0.2126 + g * 0.7152 + b * 0.0722).toString(16).padStart(2, '0');
  return `#${grey.repeat(3)}`;
}

export function presetPalette(base, preset) {
  if (preset === 'sharp') return { ...base, ...sharpContrast };
  if (preset === 'grass') return { ...base, ...minecraftGrass };
  if (preset === 'contrast') return { ...base, ...highContrast };
  if (preset === 'mono') {
    return Object.fromEntries(Object.entries(base).map(([key, value]) => [key, monoColour(value)]));
  }
  return base;
}

async function processPng(bytes, path, preset, stock) {
  const bitmap = await createImageBitmap(new Blob([bytes], { type: 'image/png' }));
  const canvas = document.createElement('canvas');
  canvas.width = bitmap.width;
  canvas.height = bitmap.height;
  const ctx = canvas.getContext('2d', { willReadFrequently: true });
  try {
    ctx.drawImage(bitmap, 0, 0);
  } finally {
    bitmap.close();
  }
  const image = ctx.getImageData(0, 0, canvas.width, canvas.height);
  const pixels = image.data;
  const backdrop = /(?:bg|background)\.png$/i.test(path);
  for (let i = 0; i < pixels.length; i += 4) {
    const r = pixels[i];
    const g = pixels[i + 1];
    const b = pixels[i + 2];
    // Match how the remote renders dark stock glyphs on a dark theme. Baked theme
    // overrides already carry their own colours and bypass that tint at draw time.
    const stockGlyph = stock && !backdrop && r + g + b < 100 && pixels[i + 3] > 30;
    const grey = stockGlyph ? 245 : r * 0.2126 + g * 0.7152 + b * 0.0722;
    const tone = preset === 'contrast' ? (backdrop ? 0 : 160 + grey * (95 / 255))
      : path.startsWith('custom/') ? 100 + grey * (155 / 255) : grey;
    pixels[i] = pixels[i + 1] = pixels[i + 2] = tone;
  }
  ctx.putImageData(image, 0, 0);
  const png = await new Promise(resolve => canvas.toBlob(resolve, 'image/png'));
  if (!png) throw new Error('Could not encode theme PNG');
  return new Uint8Array(await png.arrayBuffer());
}

export async function presetArtwork(base, stock, custom, preset) {
  const pngs = Array.from(base.keys()).filter(path => /\.png$/i.test(path));
  const files = new Map(base);
  const paths = [...pngs];
  for (const [path, bytes] of stock) {
    const override = `stock/${path}`;
    if (base.has(override)) continue;
    paths.push(override);
    files.set(override, bytes);
  }
  for (const [name, bytes] of custom) {
    const path = `custom/${name}`;
    paths.push(path);
    files.set(path, bytes);
  }
  // Keep only a small batch of decoded images and canvases alive at once.
  for (let i = 0; i < paths.length; i += 12) {
    await Promise.all(paths.slice(i, i + 12).map(async path => {
      files.set(path, await processPng(files.get(path), path, preset, path.startsWith('stock/') && !base.has(path)));
    }));
  }
  return files;
}
