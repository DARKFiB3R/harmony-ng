/**
 * Id of the tab button for a segment.
 *
 * Pair it with the `id` prop of `SegmentedTabs` so a panel can point back at its tab:
 *
 * ```svelte
 * <SegmentedTabs id="activity" ... />
 * <div role="tabpanel" aria-labelledby={segmentTabId('activity', 'running')}>…</div>
 * ```
 */
export function segmentTabId(uid: string, segmentId: string): string {
  // An id cannot hold whitespace (aria-labelledby splits on it); percent-encode the segment id.
  return `${uid}-tab-${encodeURIComponent(segmentId)}`;
}

/**
 * Share of a tight row a tab takes beyond its longest word: the characters left on its other
 * lines, so a long label does not take three lines beside a short one. Never 0, as a label can
 * also break after a hyphen.
 */
export function labelGrow(label: string): number {
  return 1 + label.length - Math.max(...label.split(' ').map((word) => word.length));
}
