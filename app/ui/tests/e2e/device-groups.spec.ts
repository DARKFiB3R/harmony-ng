import { expect, test, type Page } from '@playwright/test';
import { a11yHub } from './support/a11y-hub.ts';

/** The groups and the hidden devices in a remote's settings (docs/API.md 7.6), in a real browser. */

const headers = {
  'Access-Control-Allow-Origin': '*',
  'Access-Control-Allow-Headers': '*',
};

/** The Hub, with a button map that keeps what is saved. */
async function open(page: Page): Promise<() => Record<string, unknown>> {
  await a11yHub(page);
  let map: Record<string, unknown> = { activities: { '-1': {} }, devices: {}, layers: {} };
  await page.route('**/api/rf-mapping?slot=1', (route) => route.fulfill({ json: map, headers }));
  await page.route('**/api/rf-mapping-save?slot=1', (route) => {
    if (route.request().method() === 'POST')
      map = route.request().postDataJSON() as Record<string, unknown>;
    return route.fulfill({ json: { ok: true }, headers });
  });
  await page.route('**/api/icons', (route) =>
    route.fulfill({ json: ['bulb_on.png', 'plug_on.png'], headers }),
  );
  await page.goto('/#/settings/remotes/1');
  return () => map;
}

const save = (page: Page) => page.getByRole('button', { name: 'Save to the Hub' });

test('a group is made, given an icon and deleted', async ({ page }) => {
  const map = await open(page);
  await page.getByRole('button', { name: /^Add group/ }).click();
  const sheet = page.getByRole('dialog', { name: 'Add group' });
  await sheet.getByRole('textbox', { name: 'Name' }).fill('Cinema');
  await sheet.getByRole('checkbox').first().check();
  await sheet.getByRole('button', { name: /^Icon/ }).click();

  const icons = page.getByRole('dialog', { name: 'Icon' });
  await icons.getByRole('searchbox').fill('bulb');
  // The tile takes the click: its radio button is drawn over by the picture.
  await icons
    .locator('label')
    .filter({ has: page.locator('input[value="bulb_on.png"]') })
    .click();
  const use = icons.getByRole('button', { name: 'Use this icon' });
  await expect(use).toBeInViewport({ ratio: 1 });
  await use.click();
  await expect(sheet.getByRole('textbox', { name: 'Name' })).toHaveValue('Cinema');
  await sheet.getByRole('button', { name: 'Save' }).click();
  await expect(sheet).toBeHidden();
  expect(map()).not.toHaveProperty('deviceGroups');
  await save(page).click();
  await expect(save(page)).toBeDisabled();
  expect(map()).toHaveProperty('deviceGroups', [
    { name: 'Cinema', icon: 'bulb_on.png', devices: ['2001'] },
  ]);

  await page.getByRole('button', { name: /^Cinema/ }).click();
  await page
    .getByRole('dialog', { name: 'Cinema' })
    .getByRole('button', { name: 'Delete' })
    .click();
  await page
    .getByRole('alertdialog', { name: 'Delete Cinema?' })
    .getByRole('button', { name: 'Delete' })
    .click();
  await expect(page.getByRole('button', { name: /^Cinema/ })).toHaveCount(0);
  await save(page).click();
  await expect(save(page)).toBeDisabled();
  expect(map()).not.toHaveProperty('deviceGroups');
});

test('a device is hidden on this remote, and shown again', async ({ page }) => {
  const map = await open(page);
  const row = page.getByRole('button', { name: /^Hidden devices/ });
  await expect(row).toContainText('None');
  await row.click();
  const sheet = page.getByRole('dialog', { name: 'Hidden devices' });
  await sheet.getByRole('checkbox').first().check();
  await sheet.getByRole('button', { name: 'Save' }).click();
  await expect(sheet).toBeHidden();
  await expect(row).not.toContainText('None');
  await save(page).click();
  await expect(save(page)).toBeDisabled();
  expect(map()).toHaveProperty('hiddenDevices', ['2001']);

  await row.click();
  await sheet.getByRole('checkbox').first().uncheck();
  await sheet.getByRole('button', { name: 'Save' }).click();
  await expect(row).toContainText('None');
  await save(page).click();
  await expect(save(page)).toBeDisabled();
  expect(map()).not.toHaveProperty('hiddenDevices');
});
