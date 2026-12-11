# Nine Men's Morris, solved

Nine Men's Morris is one of the oldest board games around. People have carved its board into
Roman stonework and the benches of medieval cloisters, and they've been losing to their
friends on it for about two thousand years. This project solves it completely: for every position,
from the empty board to the last capture, it knows who wins and in exactly how many moves.

The tables come with a small web page where you can play against them. It's a fair fight
in the sense that the rules are the same for both sides.

**[Play it in your browser](https://141-147-12-180.sslip.io)**

![The web interface. The side to move has already lost here; the engine wins in 16 moves](docs/screenshot.png)

## The short version

It's a draw. If both sides play perfectly, nobody wins, which is what Ralph Gasser found
in 1996. This project gets the same answer in a different way, and goes a bit further: it
stores the exact distance to the end of the game for every position, not just the result.

That's what makes the engine annoying to play against. It follows three rules:

1. If it can win, it wins as fast as possible.
2. If it can't, it never loses.
3. If it were ever lost, it would hold out as long as it could. From the starting position
   this never happens, so rule 3 is mostly there for completeness.

The best you can do is draw. One losing move and the page tells you, politely, how many
moves you have left.

## Numbers

<table>
  <tr><td>Value of the start position</td><td>draw</td></tr>
  <tr><td>Positions, up to symmetry</td><td>26,761,357,420 (8,904,593,601 in the moving phase, 17,856,763,819 in the placement phase)</td></tr>
  <tr><td>Longest forced win</td><td>205 plies from a placement position; 203 plies in the moving phase (8 pieces against 7)</td></tr>
  <tr><td>Longest value anywhere</td><td>206 plies, so every value fits in one byte</td></tr>
</table>

A ply is one move by one side, so the longest win is about a hundred moves each. Someone
in that position has a long afternoon ahead of them.

Who wins depends mostly on how many pieces each side has left. A piece or two more is
usually enough for the side to move. When both sides are down to three and can fly to any
empty point, the side to move wins 83% of the positions. Four or five pieces against more
is close to hopeless:

![Heatmaps of the share of won positions and the longest forced win for each piece count](docs/win-map.svg)

Across the whole state space, including plenty of positions no sane game would reach,
draws are the minority:

![Bar chart of wins, draws and losses for the side to move in each phase](docs/outcomes.svg)

## Rules

The standard ones:

- Each side has nine pieces. White starts, and the sides take turns placing one piece on
  an empty point until all eighteen are on the board.
- After that, a move slides a piece to an adjacent empty point. A side with exactly three
  pieces may move to any empty point instead ("flying").
- Three in a row along a line is a mill and removes one of the opponent's pieces. Pieces in
  a mill are safe unless every opposing piece is in one. Two mills at once still remove only
  one piece.
- You lose when you're down to two pieces or can't move.
- A game that can go on forever is a draw.

## How it works

```mermaid
flowchart LR
  A[rules and move generation] --> B[symmetry and indexing]
  B --> C[GPU solver<br/>moving phase, then placement]
  C --> D[verification]
  D --> E[packed tables]
  E --> F[engine and web page]
```

**Representation.** 24 points, so each side's pieces fit in a 24-bit mask. Positions are
always stored from the side to move's point of view, which halves the work.

**Symmetry and indexing.** The board has 16 symmetries: four rotations, a mirror, and
swapping the inner and outer squares (that last one is easy to miss, but the board doesn't
care which square is which). Each position is reduced to the smallest member of its
symmetry class and gets a dense index: the symmetry class of the mover's pieces, times the
number of ways to place the opponent's pieces, plus the colexicographic rank of the
opponent's pieces among the empty points. That makes every table a plain array.

**Moving phase.** Positions are grouped by piece count, from 3 against 3 up to 9 against 9.
A capture always lands in a table with fewer pieces, so the tables are solved smallest
first, and pairs like 7 against 8 and 8 against 7 are solved together because ordinary moves
bounce between them. Inside a pair the solver does retrograde analysis as repeated sweeps.
In sweep *k*, a position becomes a win in *k* plies if one of its moves reaches a loss in
*k* − 1, and a loss in *k* if every move reaches a win. When a sweep changes nothing, and
no smaller table has anything left at that depth, whatever is still undecided is a draw.
Every position gets its own GPU thread.

**Placement phase.** Nothing can repeat in the first 18 plies, since every move takes a
piece out of someone's hand. So the placement phase has no cycles, and each level of
pieces-in-hand is solved in one pass on top of the moving phase tables.

**Storage.** Every value fits in a byte, so the tables are one byte per position, cut into
64 KB blocks, each compressed with zstd. A lookup only unpacks the block it needs, which is
cheap enough to play from.

## How we know it's right

One wrong value somewhere and the "never loses" promise is gone, so a good part of this
repository is tests, and most of them don't trust the solver at all.

- **Moves.** The move generator is checked against a second, deliberately dumb
  implementation with its own board tables, on about 445,000 positions from random games
  and random boards, plus perft counts from the start.
- **Symmetry.** All 16 maps are checked to keep adjacency and mills intact and to form a
  group, and the legal moves are checked to transform along with the board.
- **Indexing.** The index is checked to be a bijection on canonical positions. The number
  of canonical positions per table matches Burnside's lemma, and the moving phase total also
  matches a direct count over the solved tables, to the last position.
- **Every single value.** Each table is checked slot by slot: a stored value has to equal
  the best value over the position's moves. This doesn't care how the solver got there,
  and together with correct move generation it means the tables are right. The checker
  was itself tested by breaking the solver on purpose and watching it complain.
- **Independent search.** Smaller variants (three and four pieces a side) are solved end to
  end and compared with a plain memoized search that never touches the tables.
- **CPU vs GPU.** The CUDA code also compiles as ordinary C++ and is replayed on the CPU,
  and on a real GPU the four-piece tables came out byte-identical to the CPU solver's.
- **Storage.** After compression, all 546 packed tables were decoded and compared with the
  raw ones.

## Running it

You need CMake 3.24+, a C++20 compiler and Node.js. The first configure downloads zstd.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
ctest --test-dir build -C Release
```

The tables are too big for git (9.35 GB packed), so they live on Hugging Face as
[egwy7/nine-mens-morris-tables](https://huggingface.co/datasets/egwy7/nine-mens-morris-tables).
This puts them in `data/packed`, and can be re-run if the download gets interrupted:

```sh
pip install huggingface_hub
python scripts/download_tables.py
```

If you'd rather compute them yourself, you need an NVIDIA GPU with CUDA; CMake picks up
`nvcc` on its own.

```sh
./build/gpusolve --data data/full --max-total 18 --pieces 9 --verify
./build/pack data/full data/packed --level 15 --verify
```

`scripts/gpu_check.sh` builds everything, runs the tests and makes the GPU agree with the
CPU on the four-piece variant before you commit to a full run. `scripts/gpu_full.sh` does
the full solve and picks up where it left off if interrupted. `build/stats` prints table
sizes and exact position counts, and `build/tablestats` with `docs/charts.py` makes the
figures above.

Then start the server, open http://localhost:8080 and try your luck:

```sh
node web/server.js
```

## Layout

| Path | Contents |
|---|---|
| `core/` | board, rules, move generation, symmetries and indexing (header only) |
| `solver/` | CPU solver for both phases, for tests and small variants |
| `cuda/` | GPU solver |
| `pack/` | compressed table format and move selection |
| `tools/` | command line tools: `solve`, `pack`, `engine`, `probe`, `stats`, `tablestats`, `analyze` |
| `web/` | web server and the game page |
| `tests/` | tests for everything above |
| `docs/` | figures and the script that draws them |

## References

- Ralph Gasser. *Solving Nine Men's Morris.* Computational Intelligence, 1996. The first
  solution, and the first proof that it's a draw.
- Gábor E. Gévay and Gábor Danner. *Calculating Ultrastrong and Extended Solutions for
  Nine Men's Morris, Morabaraba, and Lasker Morris.* IEEE Transactions on Computational
  Intelligence and AI in Games, 2016. Their databases and program are available as
  [Malom](https://github.com/ggevay/malom). Nothing from Malom is used here.

## License

MIT
