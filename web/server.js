// Serves the page and forwards positions to the engine process.
// MORRIS_ENGINE, MORRIS_TABLES, PORT and HOST override the defaults.

const http = require("http");
const fs = require("fs");
const path = require("path");
const { spawn } = require("child_process");
const readline = require("readline");

const root = path.resolve(__dirname, "..");
const enginePath =
  process.env.MORRIS_ENGINE ||
  [path.join(root, "build", "Release", "engine.exe"), path.join(root, "build", "engine")].find((p) =>
    fs.existsSync(p)
  );
const tables = process.env.MORRIS_TABLES || path.join(root, "data", "packed");
const port = Number(process.env.PORT) || 8080;
// local only by default; set HOST=0.0.0.0 to serve other machines directly
const host = process.env.HOST || "127.0.0.1";
const publicDir = path.join(__dirname, "public");

if (!enginePath) {
  console.error("engine binary not found, build it first (cmake --build build --target engine)");
  process.exit(1);
}

const engine = spawn(enginePath, [tables], { stdio: ["pipe", "pipe", "inherit"] });
engine.on("exit", (code) => {
  console.error(`engine exited with code ${code}`);
  process.exit(1);
});

// the engine answers one line per request, in order
const waiting = [];
readline.createInterface({ input: engine.stdout }).on("line", (line) => {
  const resolve = waiting.shift();
  if (resolve) resolve(line);
});

function ask(position) {
  return new Promise((resolve) => {
    waiting.push(resolve);
    engine.stdin.write(position + "\n");
  });
}

const types = { ".html": "text/html", ".css": "text/css", ".js": "text/javascript", ".svg": "image/svg+xml" };

function serveStatic(req, res) {
  const url = new URL(req.url, "http://localhost");
  const file = path.normalize(path.join(publicDir, url.pathname === "/" ? "index.html" : url.pathname));
  if (!file.startsWith(publicDir)) {
    res.writeHead(403).end();
    return;
  }
  fs.readFile(file, (err, data) => {
    if (err) {
      res.writeHead(404).end("not found");
      return;
    }
    res.writeHead(200, { "Content-Type": types[path.extname(file)] || "application/octet-stream" });
    res.end(data);
  });
}

class BadRequest extends Error {}

function readBody(req) {
  return new Promise((resolve, reject) => {
    let body = "";
    req.on("data", (chunk) => {
      if (body === null) return; // already too large, drain the rest
      body += chunk;
      if (body.length > 1000) {
        body = null;
        reject(new BadRequest("too large"));
      }
    });
    req.on("end", () => resolve(body));
    req.on("error", reject);
  });
}

// Per-client token bucket. Behind the reverse proxy every request comes from
// localhost, so the client is taken from X-Forwarded-For in that case only.
const RATE = 10; // requests per second, sustained
const BURST = 30;
const buckets = new Map();

function clientOf(req) {
  const peer = req.socket.remoteAddress;
  const local = peer === "127.0.0.1" || peer === "::1" || peer === "::ffff:127.0.0.1";
  const forwarded = req.headers["x-forwarded-for"];
  return local && forwarded ? forwarded.split(",")[0].trim() : peer;
}

function allowed(req) {
  const now = Date.now() / 1000;
  const key = clientOf(req);
  const b = buckets.get(key) || { tokens: BURST, at: now };
  b.tokens = Math.min(BURST, b.tokens + (now - b.at) * RATE);
  b.at = now;
  const ok = b.tokens >= 1;
  if (ok) b.tokens -= 1;
  buckets.set(key, b);
  return ok;
}

setInterval(() => {
  const now = Date.now() / 1000;
  for (const [key, b] of buckets) if (now - b.at > 60) buckets.delete(key);
}, 60000).unref();

function json(res, status, body) {
  res.writeHead(status, { "Content-Type": "application/json" });
  res.end(typeof body === "string" ? body : JSON.stringify(body));
}

async function analyze(req, res) {
  if (!allowed(req)) {
    json(res, 429, { error: "too many requests" });
    return;
  }
  try {
    let s;
    try {
      s = JSON.parse(await readBody(req));
    } catch (e) {
      throw e instanceof BadRequest ? e : new BadRequest("bad request");
    }
    const ints = s && [s.white, s.black, s.whiteHand, s.blackHand];
    if (!ints || !ints.every(Number.isSafeInteger) || !["w", "b"].includes(s.turn)) {
      throw new BadRequest("bad request");
    }
    json(res, 200, await ask(`${s.white} ${s.black} ${s.whiteHand} ${s.blackHand} ${s.turn}`));
  } catch (e) {
    if (e instanceof BadRequest) json(res, 400, { error: e.message });
    else {
      console.error(e);
      json(res, 500, { error: "server error" });
    }
  }
}

http
  .createServer((req, res) => {
    if (req.method === "POST" && req.url === "/api/analyze") analyze(req, res);
    else if (req.method === "GET") serveStatic(req, res);
    else res.writeHead(405).end();
  })
  .listen(port, host, () => console.log(`http://${host}:${port}`));
