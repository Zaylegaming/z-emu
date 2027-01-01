# Online service of Z Emu

It lets players meet with a code, without an address or an open port. It runs on
[Cloudflare Workers](https://developers.cloudflare.com/workers/), and the free plan is enough.

The rooms themselves run in the Z Emu of their host. This service only:

- gives a code to each room, and shows the page of an invitation (`/i/CODE`),
- takes the messages with which a guest and the host find a way to each other,
- keeps the list of the public rooms.

Then the players are connected directly, with UDP. When their networks do not allow that, or when the host hides the
addresses, a relay (TURN) passes the data on.

## Put it online

With a Cloudflare account, do one of these:

- open <https://deploy.workers.cloudflare.com/?url=https://github.com/Zaylegaming/z-emu/tree/main/online-server> and
  follow the steps, or
- connect your fork of this repository to a Worker named `z-emu`, with `online-server` as its root directory (Settings,
  Build). Every change of the branch then puts the service online again, unless the build watch paths only hold
  `online-server/*`, or
- run `npm install` and `npx wrangler deploy` in this folder.

The address of the service is then `https://z-emu.<your subdomain>.workers.dev`. Players can see it, and Cloudflare may
have put your name in the subdomain: it can be changed on the page Workers & Pages. Opening the address in a browser
shows whether the service works.

Z Emu uses `https://z-emu.z-emu.workers.dev`. To build one that uses yours, give CMake
`-DONLINE_SERVICE_URL=https://...`. Players can also write another address in the network settings, as the web service.

### Relay

Without a relay, players behind some networks (mobile networks above all) cannot reach each other, and hiding the
addresses is refused. Two secrets turn the relay of Cloudflare on. It is free up to 1,000 GB per month for the whole
account, and then has a price.

1. In the dashboard of Cloudflare, create a TURN key in
   [Realtime, TURN Server](https://dash.cloudflare.com/?to=/:account/realtime/turn). Its secret only shows once.
2. Add its two values to the Worker as secrets, in Settings, Variables and Secrets, or with
   `npx wrangler secret put <name>`:
   - `TURN_KEY_ID`: the ID of the key,
   - `TURN_KEY_API_TOKEN`: the secret of the key.

To use your own [coturn](https://github.com/coturn/coturn) instead, started with `use-auth-secret`, set `TURN_URL`
(`turn:example.com:3478`) and `TURN_SECRET` (its `static-auth-secret`).

Never write these secrets in a file of the repository.

## What it keeps

Of a room: its name, the name of its host, a code, a fingerprint of its password, and for public rooms the players. It
is deleted when the host closes the room. The addresses of the players are passed on and not kept, except for an hour
to limit how often an address can open or join rooms. Logs are off.

## Limits

They are in `src/config.js`. A room has up to 254 players. The free plan allows 100,000 requests per day, and a player
who joins needs about two.

## Development

- `npm test` runs the tests.
- `npm run dev` runs the service on this computer, at `http://localhost:8787`.
- `node with-service.js <command>` runs a command with the service, like the automatic checks on GitHub.
