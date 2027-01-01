// Runs a command while the service runs on this computer, for automatic checks. The command gets
// its address in Z_EMU_ONLINE_SERVICE.
// Usage: node with-service.js <command> [arguments]

import { spawn, spawnSync } from "node:child_process";
import { fileURLToPath } from "node:url";

const PORT = process.env.Z_EMU_ONLINE_PORT ?? "8787";
const ADDRESS = `http://127.0.0.1:${PORT}`;

const FOLDER = fileURLToPath(new URL(".", import.meta.url));

const service = spawn(
  process.execPath,
  ["node_modules/wrangler/bin/wrangler.js", "dev", "--ip", "0.0.0.0", "--port", PORT, "--show-interactive-dev-session=false"],
  {
    cwd: FOLDER,
    stdio: ["ignore", "inherit", "inherit"],
    env: { ...process.env, WRANGLER_SEND_METRICS: "false", CI: "true" },
  },
);

async function isReady() {
  try {
    return (await fetch(`${ADDRESS}/lobby`)).ok;
  } catch {
    return false;
  }
}

let status = 1;
for (let i = 0; i < 120 && service.exitCode === null; ++i) {
  if (await isReady()) {
    const [command, ...rest] = process.argv.slice(2);
    const child = spawn(command, rest, {
      stdio: "inherit",
      env: { ...process.env, Z_EMU_ONLINE_SERVICE: ADDRESS },
    });
    status = await new Promise((resolve) => {
      child.on("error", (error) => {
        console.error(error.message);
        resolve(1);
      });
      child.on("exit", (code) => resolve(code ?? 1));
    });
    break;
  }
  await new Promise((resolve) => setTimeout(resolve, 1000));
}

if (process.platform === "win32") {
  // Windows does not stop the programs that it has started.
  spawnSync("taskkill", ["/pid", String(service.pid), "/t", "/f"]);
} else {
  service.kill();
}
process.exit(status);
