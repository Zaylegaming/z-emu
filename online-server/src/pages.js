// Copyright 2027 Z Emu Project
// Licensed under GPLv2 or any later version
// Refer to the LICENSE.txt file included.

const escape = (text) => text.replace(/[&<>"']/g, (c) => `&#${c.charCodeAt(0)};`);

function page(title, body) {
  const html = `<!doctype html>
<html lang="fr"><meta charset="utf-8"><meta name="viewport" content="width=device-width">
<title>${title}</title>
<style>
body { font: 17px/1.5 system-ui, sans-serif; max-width: 36rem; margin: 3rem auto; padding: 0 1rem;
  color-scheme: light dark }
.code { font: 700 2.5rem ui-monospace, monospace; letter-spacing: .2em; margin: 1rem 0 }
a.button { display: inline-block; padding: .6rem 1.2rem; border-radius: .5rem; background: #6d28d9;
  color: #fff; text-decoration: none }
/* Only the apps for phones open invitations. */
.phone { display: none }
@media (pointer: coarse) { .phone { display: block } }
td { padding: .2rem 2rem .2rem 0 }
</style>
${body}
</html>`;
  return new Response(html, {
    headers: {
      "Content-Type": "text/html; charset=utf-8",
      "Content-Security-Policy": "default-src 'none'; style-src 'unsafe-inline'",
      "Referrer-Policy": "no-referrer",
    },
  });
}

/** What a friend sees after opening an invitation. */
export function showInvitation(code) {
  return page(
    "Invitation Z Emu",
    `<h1>On t'invite à jouer</h1>
<p>Dans Z Emu, ouvre le menu Multijoueur, choisis « Rejoindre avec un code », puis tape :</p>
<p class="code">${code}</p>
<p class="phone"><a class="button" href="zemu://join/${code}">Ouvrir dans Z Emu</a></p>
<p>Il te faut <a href="https://github.com/Zaylegaming/z-emu">Z Emu</a> et le même jeu que ton ami.</p>`,
  );
}

/** For people who open the address of the server in a browser. */
export function showStatus(rooms, relay) {
  const rows = rooms.map(
    (room) =>
      `<tr><td>${escape(room.name)}${room.hasPassword ? " 🔒" : ""}</td>` +
      `<td>${room.players.length} / ${room.maxPlayers}</td></tr>`,
  );
  const gigabytes = (bytes) => `${Math.ceil(bytes / 1e9)} Go`;
  const use = relay && `${gigabytes(relay.used)} sur ${gigabytes(relay.limit)} en 31 jours`;
  return page(
    "Z Emu en ligne",
    `<h1>Z Emu en ligne</h1>
<p>Le service marche. Pour jouer, ouvre Z Emu, puis le menu Multijoueur.</p>
${rows.length > 0 ? `<p>Salons publics :</p><table>${rows.join("")}</table>` : "<p>Aucun salon public ouvert pour le moment.</p>"}
${relay ? `<p>Relais pour les réseaux stricts : ${use}${relay.used < relay.limit ? "" : ", fermé jusqu'à ce que ça redescende"}.</p>` : ""}`,
  );
}
