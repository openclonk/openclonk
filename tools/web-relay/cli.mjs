import { readFile } from 'node:fs/promises';
import { dirname, resolve } from 'node:path';
import { parseArgs } from 'node:util';
import { compileRooms, issueGrant } from './policy.mjs';
import { startRelay } from './relay.mjs';

async function readGrantKey(path) {
  const encoded = (await readFile(path, 'utf8')).trim();
  const key = Buffer.from(encoded, 'base64url');
  if (key.length !== 32 || key.toString('base64url') !== encoded) {
    throw new Error('grant key file must contain a base64url-encoded 32-byte secret');
  }
  return key;
}

async function main() {
  const { values, positionals: [command = 'serve', ...extra] } = parseArgs({
    allowPositionals: true,
    options: {
      config: { type: 'string' },
      enable: { type: 'boolean' },
      room: { type: 'string' },
      player: { type: 'string' },
      origin: { type: 'string' },
    },
  });
  if (extra.length || (command !== 'serve' && command !== 'issue')) throw new Error('expected serve or issue');
  if (command === 'serve' && !values.enable) {
    console.log('Private web relay is disabled.');
    return;
  }
  if (!values.config) throw new Error('--config is required');
  const configPath = resolve(values.config);
  const config = JSON.parse(await readFile(configPath, 'utf8'));
  if (config.enabled !== true) {
    console.log('Private web relay is disabled in config.');
    return;
  }

  const relativeToConfig = path => resolve(dirname(configPath), path);
  const grantKey = await readGrantKey(relativeToConfig(config.grantKeyFile));
  if (command === 'issue') {
    const room = compileRooms(config.rooms).get(values.room);
    if (!room?.origins.has(values.origin)) throw new Error('unknown room or disallowed origin');
    console.log(issueGrant(grantKey, { roomId: values.room, playerId: values.player, origin: values.origin }));
    return;
  }

  const [key, cert] = await Promise.all([
    readFile(relativeToConfig(config.tls?.key)),
    readFile(relativeToConfig(config.tls?.cert)),
  ]);
  const service = await startRelay({ enabled: true, port: config.port, tls: { key, cert }, rooms: config.rooms, grantKey });
  console.log(`Private web relay listening on wss://127.0.0.1:${service.port}`);
  const stop = () => service.close().catch(reportError);
  process.once('SIGINT', stop);
  process.once('SIGTERM', stop);
}

function reportError(error) {
  console.error(`Private web relay: ${error.message}`);
  process.exitCode = 1;
}

await main().catch(reportError);
