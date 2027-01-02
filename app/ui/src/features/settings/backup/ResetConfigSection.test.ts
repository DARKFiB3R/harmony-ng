import { render, screen, within } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { expect, it, vi } from 'vitest';
import { mockHubHttp } from '../../../test/mock-hub-http';
import ResetConfigSection from './ResetConfigSection.svelte';

it('resets only once the word is typed, with the network kept or not', async () => {
  const post = vi.fn().mockResolvedValue({ ok: true });
  render(ResetConfigSection, { http: mockHubHttp(async () => ({}), post) });
  await userEvent.click(screen.getByRole('switch', { name: /Keep the network settings/ }));
  await userEvent.click(screen.getByRole('button', { name: 'Reset configuration' }));

  const dialog = within(screen.getByRole('alertdialog', { name: 'Reset the configuration?' }));
  expect(dialog.getByText(/set up its network again/)).toBeVisible();
  const confirm = dialog.getByRole('button', { name: 'Reset and restart' });
  await userEvent.type(dialog.getByRole('textbox', { name: 'Type RESET' }), 'RESE');
  expect(confirm).toBeDisabled();
  await userEvent.type(dialog.getByRole('textbox', { name: 'Type RESET' }), 'T');
  await userEvent.click(confirm);

  expect(post).toHaveBeenCalledExactlyOnceWith('/api/system-action', {
    action: 'reset_config',
    confirm: 'RESET',
    keepNetwork: false,
  });
  expect(screen.queryByRole('alertdialog')).toBeNull();
});
