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

function readBody(req) {
  return new Promise((resolve, reject) => {
    let body = "";
    req.on("data", (chunk) => {
      body += chunk;
      if (body.length > 1000) reject(new Error("too large"));
    });
    req.on("end", () => resolve(body));
  });
}

async function analyze(req, res) {
  try {
    const s = JSON.parse(await readBody(req));
    const ints = [s.white, s.black, s.whiteHand, s.blackHand];
    if (!ints.every(Number.isInteger) || !["w", "b"].includes(s.turn)) throw new Error("bad input");
    const reply = await ask(`${s.white} ${s.black} ${s.whiteHand} ${s.blackHand} ${s.turn}`);
    res.writeHead(200, { "Content-Type": "application/json" });
    res.end(reply);
  } catch (e) {
    res.writeHead(400, { "Content-Type": "application/json" });
    res.end(JSON.stringify({ error: e.message }));
  }
}

http
  .createServer((req, res) => {
    if (req.method === "POST" && req.url === "/api/analyze") analyze(req, res);
    else if (req.method === "GET") serveStatic(req, res);
    else res.writeHead(405).end();
  })
  .listen(port, host, () => console.log(`http://${host}:${port}`));
