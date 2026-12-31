type Id = string | number;

/** The ids of a stored list as strings, without the entries that are no id. */
export function idsOf(list: unknown): string[] {
  if (!Array.isArray(list)) return [];
  return list
    .filter((id): id is Id => (typeof id === 'string' && id !== '') || typeof id === 'number')
    .map((id) => (typeof id === 'number' ? String(Math.trunc(id)) : id));
}
