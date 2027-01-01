/**
 * The words of the page drawn on more than one line, icon names aside: a name can be longer than
 * the row. Runs in the page: `page.evaluate(brokenWords)`, or on one element of it with
 * `locator.evaluate(brokenWords)`.
 */
export function brokenWords(root: Element | void): string[] {
  const broken: string[] = [];
  const texts = document.createTreeWalker(
    root ?? document.querySelector('main')!,
    NodeFilter.SHOW_TEXT,
  );
  while (texts.nextNode()) {
    const text = texts.currentNode;
    if (text.parentElement!.closest('.list-row .title')) continue;
    for (const { 0: word, index } of text.textContent!.matchAll(/[\p{L}\p{N}]+/gu)) {
      const range = document.createRange();
      range.setStart(text, index);
      range.setEnd(text, index + word.length);
      const lines = [...range.getClientRects()].filter(({ width }) => width > 0);
      if (new Set(lines.map(({ top }) => Math.round(top))).size > 1) broken.push(word);
    }
  }
  return broken;
}
