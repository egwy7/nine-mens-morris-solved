"use strict";

// point i sits at column POINTS[i][0], row POINTS[i][1] of a 7x7 grid, top left first
const POINTS = [
  [0, 0], [3, 0], [6, 0], [1, 1], [3, 1], [5, 1], [2, 2], [3, 2], [4, 2],
  [0, 3], [1, 3], [2, 3], [4, 3], [5, 3], [6, 3],
  [2, 4], [3, 4], [4, 4], [1, 5], [3, 5], [5, 5], [0, 6], [3, 6], [6, 6],
];
const MILLS = [
  [0, 1, 2], [3, 4, 5], [6, 7, 8], [9, 10, 11], [12, 13, 14], [15, 16, 17], [18, 19, 20], [21, 22, 23],
  [0, 9, 21], [3, 10, 18], [6, 11, 15], [1, 4, 7], [16, 19, 22], [8, 12, 17], [5, 13, 20], [2, 14, 23],
];
const SVG = "http://www.w3.org/2000/svg";

const xy = (i) => [50 + POINTS[i][0] * 100, 50 + POINTS[i][1] * 100];
const pointName = (i) => "abcdefg"[POINTS[i][0]] + (7 - POINTS[i][1]);
const has = (bits, i) => ((bits >>> i) & 1) === 1;

const board = document.getElementById("board");
const verdictEl = document.getElementById("verdict");
const statusEl = document.getElementById("status");
const movesEl = document.getElementById("moves");

let human = "w";
let state, analysis, selected, removal, lastMove, history, over, busy, mistake, gameId = 0;

function startState() {
  return { white: 0, black: 0, whiteHand: 9, blackHand: 9, turn: "w" };
}

async function analyze(s) {
  const res = await fetch("/api/analyze", {
    method: "POST",
    headers: { "Content-Type": "application/json" },
    body: JSON.stringify(s),
  });
  return res.json();
}

function rank(m) {
  if (m.result === "draw") return 0;
  return m.result === "win" ? 100000 - m.plies : -100000 + m.plies;
}

function pickBest(moves) {
  const top = Math.max(...moves.map(rank));
  const best = moves.filter((m) => rank(m) === top);
  return best[Math.floor(Math.random() * best.length)];
}

const delay = (ms) => new Promise((r) => setTimeout(r, ms));
const stateKey = (s) => `${s.white},${s.black},${s.whiteHand},${s.blackHand},${s.turn}`;

// #w=..&b=..&wh=..&bh=..&t=w|b&you=w|b opens the page on that position
function stateFromHash() {
  const p = new URLSearchParams(location.hash.slice(1));
  if (!p.has("w") || !p.has("b")) return null;
  const n = (k, d) => (p.has(k) ? Number(p.get(k)) : d);
  if (p.get("you") === "b") human = "b";
  return { white: n("w", 0), black: n("b", 0), whiteHand: n("wh", 0), blackHand: n("bh", 0), turn: p.get("t") === "b" ? "b" : "w" };
}

function newGame(seat, from) {
  if (seat) human = seat;
  gameId++;
  state = from || startState();
  analysis = null;
  selected = null;
  removal = null;
  lastMove = null;
  history = new Map();
  over = null;
  mistake = false;
  movesEl.innerHTML = "";
  document.querySelectorAll(".seat button").forEach((b) =>
    b.setAttribute("aria-checked", String(b.dataset.seat === human))
  );
  nextTurn();
}

async function nextTurn() {
  const id = gameId;
  busy = true;
  render();
  let a;
  try {
    a = await analyze(state);
  } catch {
    a = { error: "The engine can't be reached. Check that the server is running." };
  }
  if (id !== gameId) return;
  analysis = a;
  if (a.error) {
    over = { text: "Something went wrong.", detail: a.error };
    busy = false;
    render();
    return;
  }

  const key = stateKey(state);
  history.set(key, (history.get(key) || 0) + 1);
  if (history.get(key) >= 3) {
    over = { text: "Draw by repetition.", detail: "The same position came up three times." };
  } else if (a.over) {
    over =
      state.turn === human
        ? { text: "The engine won.", detail: "You have no legal move or fewer than three pieces." }
        : { text: "You won.", detail: "The engine has no legal move or fewer than three pieces." };
  }
  if (over) {
    busy = false;
    render();
    return;
  }

  if (state.turn !== human) {
    await delay(450);
    if (id !== gameId) return;
    play(pickBest(a.moves), false);
  } else {
    busy = false;
    render();
  }
}

function play(move, byHuman) {
  if (byHuman) mistake = analysis.result !== "loss" && move.result === "loss";
  const color = state.turn === "w" ? "white" : "black";
  logMove(move, byHuman, color);
  lastMove = move;
  state = move.state;
  selected = null;
  removal = null;
  nextTurn();
}

function logMove(m, byHuman, color) {
  let text = m.from < 0 ? pointName(m.to) : `${pointName(m.from)}–${pointName(m.to)}`;
  if (m.remove >= 0) text += ` ×${pointName(m.remove)}`;
  const li = document.createElement("li");
  li.textContent = `${byHuman ? "You" : "Engine"} ${text}`;
  li.className = color;
  movesEl.appendChild(li);
  movesEl.scrollTop = movesEl.scrollHeight;
}

function humanMoves() {
  if (busy || over || !analysis || state.turn !== human) return [];
  return analysis.moves;
}

function humanHand() {
  return human === "w" ? state.whiteHand : state.blackHand;
}

function choose(candidates) {
  if (!candidates.length) return;
  if (candidates[0].remove >= 0) {
    removal = candidates;
    render();
  } else {
    play(candidates[0], true);
  }
}

function onPoint(i) {
  const legal = humanMoves();
  if (!legal.length) return;

  if (removal) {
    const m = removal.find((c) => c.remove === i);
    if (m) play(m, true);
    else {
      removal = null;
      render();
    }
    return;
  }

  if (humanHand() > 0) {
    choose(legal.filter((m) => m.from < 0 && m.to === i));
    return;
  }

  const mine = human === "w" ? state.white : state.black;
  if (has(mine, i) && legal.some((m) => m.from === i)) {
    selected = selected === i ? null : i;
    render();
  } else if (selected !== null) {
    choose(legal.filter((m) => m.from === selected && m.to === i));
  }
}

function el(name, attrs, parent) {
  const node = document.createElementNS(SVG, name);
  for (const [k, v] of Object.entries(attrs)) node.setAttribute(k, v);
  if (parent) parent.appendChild(node);
  return node;
}

function drawDefs() {
  const defs = el("defs", {}, board);
  const stone = (id, light, dark) => {
    const g = el("radialGradient", { id, cx: "38%", cy: "32%", r: "75%" }, defs);
    el("stop", { offset: "0%", "stop-color": light }, g);
    el("stop", { offset: "100%", "stop-color": dark }, g);
  };
  stone("bone", "#fbf8f1", "#cfc6b4");
  stone("basalt", "#56606a", "#1d2124");
}

function drawLines() {
  for (const cls of ["line-shadow", "line"]) {
    for (const [a, , c] of MILLS) {
      const [x1, y1] = xy(a), [x2, y2] = xy(c);
      el("line", { x1, y1, x2, y2, class: cls }, board);
    }
  }
}

function render() {
  board.innerHTML = "";
  drawDefs();
  drawLines();

  const legal = humanMoves();
  const placing = humanHand() > 0;
  let white = state.white, black = state.black;

  // while choosing what to remove, show the piece already moved
  if (removal) {
    const m = removal[0];
    const mover = human === "w" ? "white" : "black";
    let bits = mover === "white" ? white : black;
    if (m.from >= 0) bits &= ~(1 << m.from);
    bits |= 1 << m.to;
    if (mover === "white") white = bits; else black = bits;
  }

  const targets = new Set();
  if (!removal) {
    if (selected !== null) legal.filter((m) => m.from === selected).forEach((m) => targets.add(m.to));
  }
  const removable = new Set(removal ? removal.map((m) => m.remove) : []);
  const movable = new Set(!placing && !removal ? legal.map((m) => m.from) : []);

  for (let i = 0; i < 24; i++) {
    const [x, y] = xy(i);
    const occupant = has(white, i) ? "white" : has(black, i) ? "black" : null;
    const actionable = targets.has(i) || removable.has(i) || movable.has(i) || !!removal || (placing && !occupant);

    const g = el("g", { class: "point" + (actionable && legal.length ? " can-act" : ""), tabindex: legal.length ? 0 : -1, role: "button" }, board);
    g.setAttribute("aria-label", `${pointName(i)}, ${occupant ? occupant + " piece" : "empty"}`);
    el("circle", { cx: x, cy: y, r: 40, class: "hit" }, g);

    if (occupant) {
      const p = el("g", { class: `piece piece-${occupant}` }, g);
      el("circle", { cx: x, cy: y + 3, r: 30, fill: "rgba(0,0,0,0.35)" }, p);
      el("circle", { cx: x, cy: y, r: 30, class: "stone" }, p);
      el("circle", { cx: x, cy: y, r: 30, class: "rim" }, p);
    } else {
      el("circle", { cx: x, cy: y, r: 7, class: "dot" }, g);
    }
    if (targets.has(i)) el("circle", { cx: x, cy: y, r: 11, class: "target" }, g);
    if (selected === i) el("circle", { cx: x, cy: y, r: 37, class: "selected-ring" }, g);
    if (removable.has(i)) el("circle", { cx: x, cy: y, r: 37, class: "remove-ring" }, g);
    if (lastMove && lastMove.to === i && !removal) el("circle", { cx: x, cy: y, r: 42, class: "last-ring" }, g);

    g.addEventListener("click", () => onPoint(i));
    g.addEventListener("keydown", (e) => {
      if (e.key === "Enter" || e.key === " ") {
        e.preventDefault();
        onPoint(i);
      }
    });
  }

  renderHands();
  renderText(placing, legal);
}

function renderHands() {
  const fill = (id, count, color) => {
    const box = document.getElementById(id);
    box.innerHTML = "";
    for (let k = 0; k < count; k++) {
      const s = document.createElement("span");
      s.className = `pebble pebble-${color}`;
      box.appendChild(s);
    }
    box.setAttribute("aria-label", `${count} in hand`);
  };
  const engine = human === "w" ? "b" : "w";
  // a placement waiting for its removal already took a piece from the hand
  const pending = removal && removal[0].from < 0 ? 1 : 0;
  fill("hand-you", (human === "w" ? state.whiteHand : state.blackHand) - pending, human === "w" ? "white" : "black");
  fill("hand-engine", engine === "w" ? state.whiteHand : state.blackHand, engine === "w" ? "white" : "black");
}

function movesWord(n) {
  return `${n} ${n === 1 ? "move" : "moves"}`;
}

function renderText(placing, legal) {
  if (over) {
    verdictEl.textContent = over.text;
    statusEl.textContent = over.detail + " Start a new game to play again.";
    return;
  }
  if (analysis) {
    // the stored value belongs to the side to move; turn it around when that is the engine
    let result = analysis.result;
    if (state.turn !== human && result !== "draw") result = result === "win" ? "loss" : "win";
    const n = Math.ceil(analysis.plies / 2);
    if (result === "draw") verdictEl.textContent = "Still a draw.";
    else if (result === "loss")
      verdictEl.textContent = (mistake ? "That move loses. " : "") + `The engine wins in ${movesWord(n)}.`;
    else verdictEl.textContent = `You can win in ${movesWord(n)}.`;
  }

  if (busy || state.turn !== human) {
    statusEl.textContent = "Engine to move.";
  } else if (removal) {
    statusEl.textContent = "Mill. Remove one of the engine's pieces.";
  } else if (placing) {
    statusEl.textContent = `Place a piece on an empty point. ${humanHand()} left in hand.`;
  } else if (selected !== null) {
    statusEl.textContent = "Choose where to move it.";
  } else {
    const mine = human === "w" ? state.white : state.black;
    let count = 0;
    for (let i = 0; i < 24; i++) if (has(mine, i)) count++;
    statusEl.textContent =
      count === 3 ? "Three pieces left: you can jump to any empty point." : "Pick a piece to move along a line.";
  }
}

document.getElementById("new-game").addEventListener("click", () => newGame());
document.querySelectorAll(".seat button").forEach((b) => b.addEventListener("click", () => newGame(b.dataset.seat)));

newGame(null, stateFromHash());
