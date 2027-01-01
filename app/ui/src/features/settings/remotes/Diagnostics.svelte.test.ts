import { render, screen, waitFor } from '@testing-library/svelte';
import userEvent from '@testing-library/user-event';
import { expect, it, vi } from 'vitest';
import Diagnostics from './Diagnostics.svelte';

it('uses the selected slot, requests only on demand and allows cancellation', async () => {
  const user = userEvent.setup();
  const idle = { capable: true, state: 'idle', received: 0, total: 0 };
  const http = {
    get: vi.fn().mockResolvedValue(idle),
    post: vi
      .fn()
      .mockResolvedValueOnce({ ...idle, state: 'waiting' })
      .mockResolvedValue(idle),
  };
  render(Diagnostics, { http, slot: 2, locked: false });
  expect(http.get).not.toHaveBeenCalled();
  await user.click(screen.getByText('Remote diagnostics'));
  await waitFor(() => expect(http.get).toHaveBeenCalledWith('/api/rf/diag-status?slot=2'));
  await user.selectOptions(screen.getByLabelText('Log source'), 'ui');
  await user.click(screen.getByText('Collect'));
  expect(http.post).toHaveBeenCalledWith('/api/rf/diag-start?slot=2&source=ui&kb=2');
  await user.click(await screen.findByText('Cancel'));
  expect(http.post).toHaveBeenCalledWith('/api/rf/diag-cancel?slot=2');
});

it('keeps collection disabled until a compatible remote reports its version', async () => {
  const user = userEvent.setup();
  const http = {
    get: vi.fn().mockResolvedValue({ state: 'idle', capable: false, received: 0, total: 0 }),
    post: vi.fn(),
  };
  render(Diagnostics, { http, slot: 6, locked: false });
  await user.click(screen.getByText('Remote diagnostics'));
  await screen.findByText('Waiting for a compatible remote to report its version.');
  expect(screen.getByRole('button', { name: 'Collect' })).toBeDisabled();
  expect(http.post).not.toHaveBeenCalled();
});

it('retries missed polls and ignores a late status after Cancel', async () => {
  const user = userEvent.setup();
  const waiting = { capable: true, state: 'waiting', received: 0, total: 0 };
  let resolvePoll!: (value: typeof waiting) => void;
  const http = {
    get: vi
      .fn()
      .mockResolvedValueOnce(waiting)
      .mockRejectedValueOnce(new Error('offline'))
      .mockReturnValueOnce(
        new Promise<typeof waiting>((resolve) => {
          resolvePoll = resolve;
        }),
      ),
    post: vi.fn().mockResolvedValue({ ...waiting, state: 'idle' }),
  };
  render(Diagnostics, { http, slot: 2, locked: false });
  await user.click(screen.getByText('Remote diagnostics'));
  const cancel = await screen.findByText('Cancel');
  await waitFor(() => expect(http.get).toHaveBeenCalledTimes(3), { timeout: 6000 });
  await user.click(cancel);
  expect(http.post).toHaveBeenCalledWith('/api/rf/diag-cancel?slot=2');
  resolvePoll(waiting);
  expect(await screen.findByRole('button', { name: 'Collect' })).toBeEnabled();
}, 10000);
