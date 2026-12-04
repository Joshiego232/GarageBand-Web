/* Starts the packaged Next.js standalone server using the bundled Node sidecar. */
const fs = require("node:fs");
const path = require("node:path");

const standaloneDir = path.join(__dirname, "standalone");
const serverFile = path.join(standaloneDir, "server.js");

if (!fs.existsSync(serverFile)) {
  console.error("GarageBand Web Studio server bundle is missing:", serverFile);
  process.exit(1);
}

process.env.NODE_ENV = "production";
process.env.NEXT_TELEMETRY_DISABLED = "1";
process.env.HOSTNAME = process.env.HOSTNAME || "127.0.0.1";
process.env.PORT = process.env.PORT || "3210";

process.chdir(standaloneDir);
require(serverFile);
