<script lang="ts">
  import type { IconWeights } from '../icons/phosphor';
  import Icon from './Icon.svelte';
  import { labelGrow, segmentTabId } from './segmented-tabs';

  export interface SegmentItem {
    id: string;
    label: string;
    /** Decorative, before the label: the label alone names the tab. */
    icon?: IconWeights;
    disabled?: boolean;
  }

  interface Props {
    /** Accessible name of the tab list. */
    label: string;
    segments: SegmentItem[];
    /** Break a long list of tabs into full rows before a label takes two lines. */
    wrap?: boolean;
    /** Id of the selected segment. */
    selected: string;
    onselect: (id: string) => void;
    /**
     * Prefix of the tab ids. Pass one to reference the tabs from their panels with
     * `segmentTabId`; otherwise a stable id is generated.
     */
    id?: string;
    /** Id of the panel each segment controls, used for `aria-controls`. */
    panelId?: (segmentId: string) => string;
  }

  let { label, segments, selected, onselect, id, panelId, wrap = false }: Props = $props();

  const generatedId = $props.id();
  const uid = $derived(id ?? generatedId);
  let root = $state<HTMLDivElement>();

  const enabled = $derived(segments.filter((segment) => !segment.disabled));
  const activeId = $derived(
    enabled.some((segment) => segment.id === selected) ? selected : (enabled[0]?.id ?? ''),
  );

  function focusSegment(id: string): void {
    // Compare the data attribute instead of building a selector: an id may hold any character.
    const button = Array.from(root?.querySelectorAll<HTMLButtonElement>('[role="tab"]') ?? []).find(
      (tab) => tab.dataset.segmentId === id,
    );
    button?.focus();
  }

  function onkeydown(event: KeyboardEvent): void {
    if (!(event.target instanceof HTMLElement)) return;

    const id = event.target.dataset.segmentId;
    if (!id || enabled.length === 0) return;

    const index = enabled.findIndex((segment) => segment.id === id);
    let next: SegmentItem | undefined;

    switch (event.key) {
      case 'ArrowRight':
        next = enabled[(index + 1) % enabled.length];
        break;
      case 'ArrowLeft':
        next = enabled[(index - 1 + enabled.length) % enabled.length];
        break;
      case 'Home':
        next = enabled[0];
        break;
      case 'End':
        next = enabled[enabled.length - 1];
        break;
      default:
        return;
    }

    event.preventDefault();
    if (!next) return;
    onselect(next.id);
    focusSegment(next.id);
  }
</script>

<!-- The tab buttons are the focus targets; the tablist itself needs no tab stop. -->
<!-- svelte-ignore a11y_interactive_supports_focus -->
<div
  class="segmented-tabs"
  class:wrap
  role="tablist"
  aria-label={label}
  bind:this={root}
  {onkeydown}
>
  {#each segments as segment (segment.id)}
    <button
      type="button"
      role="tab"
      id={segmentTabId(uid, segment.id)}
      class="segment"
      class:with-icon={segment.icon}
      aria-selected={segment.id === selected}
      aria-controls={panelId?.(segment.id)}
      tabindex={segment.id === activeId ? 0 : -1}
      disabled={segment.disabled}
      data-segment-id={segment.id}
      data-label={segment.label}
      style:--label-grow={labelGrow(segment.label)}
      onclick={() => onselect(segment.id)}
    >
      {#if segment.icon}
        <Icon paths={segment.icon[segment.id === selected ? 'fill' : 'regular']} size={20} />
      {/if}
      {segment.label}
    </button>
  {/each}
</div>

<style>
  .segmented-tabs {
    display: inline-flex;
    flex-wrap: wrap;
    /* The track ends after its last tab, in a column that stretches its children too. */
    width: fit-content;
    max-width: 100%;
    padding: var(--space-1);
    /* A pill on one row, the same corners on two. */
    border-radius: calc(var(--touch-min) / 2 + var(--space-1));
    background: var(--key);
    font-family: var(--font-sans);
  }

  .segment {
    /* A label too long for its share takes two lines between words. Once the longest words no longer
       fit side by side, the tabs take a second row: no word is cut. */
    flex: var(--label-grow) 1 min-content;
    min-width: 0;
    max-width: max-content;
    overflow-wrap: break-word;
    min-height: var(--touch-min);
    /* Narrower on a phone: three labels such as Installed, Marketplace, Repositories fit 360 px. */
    padding: var(--space-1) clamp(var(--space-3), 4vw, var(--space-5));
    border: 0;
    border-radius: var(--radius-full);
    background: transparent;
    color: var(--text-variant);
    font-family: var(--font-sans);
    font-size: var(--size-label);
    font-weight: 500;
    line-height: 1.2;
    cursor: pointer;
  }

  .with-icon {
    display: inline-flex;
    align-items: center;
    justify-content: center;
    /* The icon takes room from the padding: more tabs fit on a row of a phone. */
    gap: var(--space-1);
    padding-inline: var(--space-3);
  }

  /* Long lists (e.g. IR sources) take a second row before a label takes two lines. */
  .wrap {
    border-radius: var(--radius-card);
  }

  .wrap .segment {
    flex: 1 1 auto;
    max-width: 100%;
  }

  .segment[aria-selected='true'] {
    background: var(--primary-container);
    color: var(--on-primary-container);
    font-weight: 600;
  }

  .segment:focus-visible {
    outline: none;
    box-shadow: var(--focus-ring);
  }

  .segment:disabled {
    opacity: 0.35;
    cursor: default;
  }
</style>
