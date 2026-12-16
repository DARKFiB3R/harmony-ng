const encoder = new TextEncoder();

// Plain ustar is readable by the handset's existing BusyBox tar.
export function packTheme(directory, files) {
  const records = [];
  for (const [name, data] of files) {
    const path = `${directory}/${name}`;
    if (!/^[a-z0-9._/-]+$/i.test(path) || path.split('/').some(part => !part || part === '.' || part === '..')) {
      throw new Error('Unsupported theme file path');
    }
    const split = path.length > 100 ? path.lastIndexOf('/') : -1;
    const filename = path.slice(split + 1);
    if (split > 155 || filename.length > 100) throw new Error('Theme file path is too long');
    const header = new Uint8Array(512);
    const put = (offset, value) => header.set(encoder.encode(value), offset);
    put(0, filename);
    put(100, '0000644');
    put(108, '0000000');
    put(116, '0000000');
    put(124, data.length.toString(8).padStart(11, '0'));
    put(136, '00000000000');
    put(148, '        ');
    put(156, '0');
    put(257, 'ustar\0' + '00');
    if (split > 0) put(345, path.slice(0, split));
    put(148, header.reduce((sum, byte) => sum + byte, 0).toString(8).padStart(6, '0') + '\0 ');
    records.push(header, data, new Uint8Array((512 - data.length % 512) % 512));
  }
  return new Blob([...records, new Uint8Array(1024)], { type: 'application/x-tar' });
}
