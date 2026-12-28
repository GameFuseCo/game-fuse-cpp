// A P2P Multiplayer player made with the GameFuse JavaScript SDK, run in Node, for the Unreal
// automation test GameFuse.P2P.Direct.Interop (Source/GameFuse/Private/Multiplayer/Tests/GameFuseP2PTests.cpp).
// It and the Unreal player meet in a queue and connect with real WebRTC data channels.
//
//   node node-player.mjs --sdk <game-fuse-js>/V3/gameFuseP2PMultiplayer.js --api http://localhost:3191
//        --game-id <id> --game-token <token> --queue <queue> --role host|client
//
// --role host: joins first and waits for the Unreal player. --role client: joins once the Unreal
// player is waiting in the queue (it leaves and tries again while it would be the host itself).
// Both sides do the same: the host sets the state { host: <sdk> }; both broadcast "hello" { sdk } and
// answer the other's with sendTo "echo" { sdk, got }; the client then sends "ready" and the host ends
// the session. Exits 0 when all of it happened, 1 with what did not.

import { createRequire } from 'node:module';
import path from 'node:path';

const argument = (name) => {
  const at = process.argv.indexOf(`--${name}`);
  return at > -1 ? process.argv[at + 1] : undefined;
};
const sdkPath = path.resolve(argument('sdk') ?? '');
const role = argument('role') ?? 'host';
const { GameFuseP2PMultiplayer } = createRequire(import.meta.url)(sdkPath);
const sleep = (ms) => new Promise((resolve) => setTimeout(resolve, ms));
const say = (text) => console.log(`[node player] ${text}`);

async function until(check, what, timeoutMs) {
  const end = Date.now() + timeoutMs;
  while (Date.now() < end) {
    const found = check();
    if (found) return found;
    await sleep(50);
  }
  throw new Error(`Timed out waiting for ${what}.`);
}

async function join() {
  const end = Date.now() + 240_000;
  while (Date.now() < end) {
    // iceServers: []: both players are on this machine, so no STUN server is asked.
    const p2p = new GameFuseP2PMultiplayer({ apiUrl: argument('api'), gameId: Number(argument('game-id')), gameToken: argument('game-token'), iceServers: [] });
    await p2p.signInAsGuest();
    const session = await p2p.joinQueue(argument('queue'), { maxPlayers: 2, clientVersion: '1', options: { sdk: 'js' } });
    if (role === 'host' || !session.isHost) return session;
    session.leave(); // nobody is waiting yet
    await sleep(1000);
  }
  throw new Error('The Unreal player never joined the queue.');
}

async function main() {
  const session = await join();
  say(`in room ${session.code} as the ${session.isHost ? 'host' : 'client'}`);
  const messages = [];
  let closed = null;
  session.on('message', (type, data, from) => messages.push({ type, data, from: from.id }));
  session.on('closed', (reason) => { closed = reason; });
  const message = (type) => messages.find((m) => m.type === type);

  await until(() => session.players.length === 2 && session.players.every((p) => p.connected) && session.host, 'the Unreal player to connect', 240_000);
  say('connected to the Unreal player');
  const isHost = session.isHost;
  if (isHost) session.setState({ host: 'js' });
  session.broadcast('hello', { sdk: 'js' });

  const hello = await until(() => message('hello'), 'the Unreal player\'s hello', 30_000);
  if (hello.data.sdk !== 'unreal') throw new Error(`hello came from ${JSON.stringify(hello.data)}`);
  session.sendTo(hello.from, 'echo', { sdk: 'js', got: hello.data.sdk });
  const echo = await until(() => message('echo'), 'the echo of my hello', 30_000);
  if (echo.data.got !== 'js') throw new Error(`the echo was ${JSON.stringify(echo.data)}`);
  await until(() => session.state.host, 'the state', 30_000);
  if (session.state.host !== (isHost ? 'js' : 'unreal')) throw new Error(`the state is ${JSON.stringify(session.state)}`);
  say(`messages both ways and the state ${JSON.stringify(session.state)}`);

  if (isHost) {
    await until(() => message('ready'), 'the Unreal player\'s ready', 30_000);
    session.end({ results: [{ userId: session.me.id, score: 1, place: 1 }] });
  } else {
    session.send('ready', {});
  }
  await until(() => closed, 'the session to close', 30_000);
  if (closed !== 'ended') throw new Error(`closed with ${closed}`);
  say('closed: ended');
}

let failed = false;
try {
  await main();
} catch (error) {
  failed = true;
  console.error(`[node player] FAILED: ${error.message}`);
}
// node-datachannel can keep the process running after every connection is closed; this stops it.
await sleep(700);
try {
  const nodeDataChannel = createRequire(sdkPath)('node-datachannel');
  nodeDataChannel.cleanup?.();
} catch { /* nothing to clean up */ }
process.exit(failed ? 1 : 0);
