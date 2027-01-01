import { expect, test, type Page } from '@playwright/test';
import { a11yHub } from './support/a11y-hub.ts';
import { brokenWords } from './support/broken-words.ts';

/** The custom icons of the Hub (Settings): their rows, and what is done with each one. */
const screen = '/#/settings/icons';
const moreFor = (page: Page, icon: string) =>
  page.getByRole('listitem').filter({ hasText: icon }).getByRole('button');

for (const locale of ['en', 'de', 'es', 'fr', 'it', 'nl', 'nb', 'nn']) {
  test.describe(locale, () => {
    test.use({ locale });

    test('keeps every word whole on a phone, also with text at 200 %', async ({ page }) => {
      await a11yHub(page);
      await page.goto(screen);
      await expect(page.locator('html')).toHaveAttribute('lang', locale);
      await expect(page.getByText('custom_kodi.png')).toBeVisible();
      const more = moreFor(page, 'custom_kodi.png');

      for (const width of [320, 360]) {
        for (const textSize of ['100%', '200%']) {
          await test.step(`${width} px, text at ${textSize}`, async () => {
            await page.setViewportSize({ width, height: 800 });
            await page.evaluate((size) => {
              document.documentElement.style.fontSize = size;
            }, textSize);
            expect(await page.evaluate(brokenWords)).toEqual([]);

            await more.click();
            await expect(page.getByRole('menuitem')).toHaveCount(2);
            for (const item of await page.getByRole('menuitem').all())
              await expect(item).toBeInViewport({ ratio: 1 });
            expect(await page.evaluate(brokenWords)).toEqual([]);
            expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(width);
            await page.keyboard.press('Escape');

            const { width: across, height } = (await more.boundingBox())!;
            expect(Math.min(across, height)).toBeGreaterThanOrEqual(48);
          });
        }
      }
    });
  });
}

test.describe('in French', () => {
  test.use({ locale: 'fr' });

  test('writes the sizes with the units and the comma of the language', async ({ page }) => {
    await a11yHub(page);
    await page.goto(screen);
    const row = page.getByRole('listitem').filter({ hasText: 'custom_kodi.png' });
    await expect(row).toContainText('1,2 Ko');
    await expect(page.getByText('2,2 / 512 Ko')).toBeVisible();
  });
});

test('sends or deletes the icon its menu names, by keyboard', async ({ page }) => {
  await a11yHub(page);
  const pushes: string[] = [];
  await page.route('**/api/rf/push-icon*', (route) => {
    pushes.push(new URL(route.request().url()).searchParams.get('id')!);
    return route.fulfill({ json: { ok: true } });
  });
  await page.goto(screen);

  const more = page.getByRole('button', { name: 'More for activity_12.png' });
  await more.press('Enter');
  await expect(page.getByRole('menuitem', { name: 'Send to remotes' })).toBeFocused();
  await page.keyboard.press('Enter');
  await expect.poll(() => pushes).toEqual(['12']);

  await more.press('Enter');
  await page.keyboard.press('ArrowDown');
  await expect(page.getByRole('menuitem', { name: 'Delete' })).toBeFocused();
  await page.keyboard.press('Enter');
  await expect(page.getByRole('alertdialog')).toContainText('activity_12.png');
});
