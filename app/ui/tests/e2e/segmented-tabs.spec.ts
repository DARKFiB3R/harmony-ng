import { expect, test } from '@playwright/test';
import { a11yHub } from './support/a11y-hub.ts';
import { brokenWords } from './support/broken-words.ts';

/** Three tabs with long names: a device with a control panel, and the plugins. */
const screens = ['/devices/2001', '/settings/plugins'];

for (const locale of ['en', 'de', 'es', 'fr', 'it', 'nl', 'nb', 'nn']) {
  test.describe(locale, () => {
    test.use({ locale });

    for (const screen of screens) {
      test(`the tabs of ${screen} keep every word whole on a phone`, async ({ page }) => {
        await a11yHub(page);
        await page.goto(`/#${screen}`);
        await expect(page.locator('html')).toHaveAttribute('lang', locale);
        const tabs = page.getByRole('tab');
        await expect(tabs).toHaveCount(3);

        for (const width of [320, 360]) {
          await page.setViewportSize({ width, height: 800 });
          // The selected label is bold, so wider: each one in turn.
          for (const tab of await tabs.all()) {
            await tab.click();
            await expect(tab).toHaveAttribute('aria-selected', 'true');
            expect(await page.getByRole('tablist').evaluate(brokenWords)).toEqual([]);
            for (const each of await tabs.all()) {
              await expect(each).toBeInViewport({ ratio: 1 });
              expect((await each.boundingBox())!.height).toBeGreaterThanOrEqual(48);
            }
            expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(width);
          }
        }
      });
    }
  });
}

test('the arrow keys move along tabs on two rows', async ({ page }) => {
  await page.setViewportSize({ width: 320, height: 800 });
  await a11yHub(page);
  await page.goto('/#/settings/plugins');
  const tabs = page.getByRole('tab');
  await expect(tabs).toHaveCount(3);
  const tops = await tabs.evaluateAll((all) => all.map((tab) => tab.getBoundingClientRect().top));
  expect(new Set(tops).size).toBe(2);

  await tabs.first().focus();
  for (const index of [1, 2, 0]) {
    await page.keyboard.press('ArrowRight');
    await expect(tabs.nth(index)).toBeFocused();
    await expect(tabs.nth(index)).toHaveAttribute('aria-selected', 'true');
  }
});
