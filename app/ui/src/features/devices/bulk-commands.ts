import { isMacro, saveCommand, saveCommands, type CommandsHttp } from '../../lib/services/commands';
import { commandIndex, commandOf } from '../../lib/services/devices';
import type { Activity, ActivityStep, Device, DeviceCommand } from '../../lib/services/types';
import { allSteps, readSequence, stepKind } from '../activities/sequence';
import { commandTransport, type CommandMatch } from './devices';
import type { CommandForm } from './command-form';

/** What a bulk edit changes; a field left out stays as each command has it. */
export type IrChanges = Partial<Pick<CommandForm, 'repeats' | 'port' | 'commandClass'>>;

/** Names a command while the list changes: its stable id, its place only when it has none. */
export function selectionKey({ device, command, slot }: CommandMatch): string {
  return command.id === undefined ? `${device.id}#${slot}` : `${device.id}:${command.id}`;
}

/** Whether a command is sent as infrared: a sequence and a Bluetooth script are not. */
export function isIrCommand(device: Device, command: DeviceCommand): boolean {
  return (
    !isMacro(command) && command.isMacro !== true && commandTransport(device, command) === 'ir'
  );
}

/**
 * Changes infrared commands. Those with one code go in one batch, which the Hub writes at once;
 * a batch stores its `raw` as both codes, so a command whose two codes differ is saved by itself.
 */
export async function changeIrCommands(
  http: CommandsHttp,
  deviceId: string,
  commands: readonly DeviceCommand[],
  changes: IrChanges,
): Promise<void> {
  const codeOf = ({ raw, keyCode }: DeviceCommand) =>
    raw && keyCode && raw !== keyCode ? undefined : raw || keyCode;
  const batch = commands.filter((command) => command.id !== undefined && codeOf(command));
  if (batch.length > 0) {
    await saveCommands(
      http,
      deviceId,
      batch.map((command) => ({
        name: command.name,
        commandId: String(command.id),
        ...(command.transport && { transport: command.transport }),
        raw: codeOf(command),
        ...changes,
      })),
    );
  }
  for (const command of commands) {
    if (!batch.includes(command)) {
      await saveCommand(http, deviceId, { name: command.name, ...changes }, command);
    }
  }
}

/**
 * What still uses one of these commands: the activities and devices whose sequences send it, and
 * the device's own sequences that stay. Each name once.
 */
export function usersOf(
  device: Device,
  commands: readonly DeviceCommand[],
  activities: readonly Activity[],
  devices: readonly Device[],
): string[] {
  const all = device.commands.map(commandOf);
  const chosen = new Set(commands.map((command) => all.findIndex((each) => same(each, command))));
  const uses = (step: Parameters<typeof commandIndex>[1]) => chosen.has(commandIndex(all, step));
  const sends = (steps: readonly ActivityStep[]) =>
    allSteps(steps).some(
      (step) =>
        stepKind(step) === 'command' &&
        String(step.deviceId) === device.id &&
        Boolean(step.command) &&
        uses(step),
    );
  const names = [
    ...activities
      .filter((each) =>
        sends([...readSequence(each.startSequence), ...readSequence(each.stopSequence)]),
      )
      .map((each) => each.name),
    ...devices
      .filter((each) => sends([...(each.powerOnSequence ?? []), ...(each.powerOffSequence ?? [])]))
      .map((each) => each.name),
    ...all
      .filter(
        (each, index) =>
          !chosen.has(index) &&
          (each.macroSteps ?? []).some((step) => step.type === 'command' && uses(step)),
      )
      .map((each) => each.name),
  ];
  return [...new Set(names)];
}

const same = (a: DeviceCommand, b: DeviceCommand) =>
  a === b || (a.id !== undefined && a.id === b.id);
