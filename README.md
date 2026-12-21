<p align="center"><img src="logo.svg" alt="Klystron" width="480"></p>

# Klystron

Klystron is a UCI chess engine written in C++20 by Shubham Phapale.
It has no board of its own, so use it with a chess GUI such as Cute Chess, En Croissant or Arena.

## Download

Binaries for Windows, Linux and macOS are on the [releases page](https://github.com/ShubhamPhapale/klystron/releases).

| Build | Runs on |
|---|---|
| x86-64-v3 | CPUs with AVX2, the fastest choice |
| x86-64-v2 | CPUs with POPCNT |
| x86-64 | any 64-bit x86 CPU |
| macos-arm64 | Apple silicon |

## Features

- NNUE evaluation with a (768->256)x2->8 network, built into the binary
- Hand-crafted evaluation, used when NNUE is off
- Principal variation search with a shared transposition table
- Lazy SMP
- Syzygy tablebases
- Chess960

## Strength

Klystron 3.0 is estimated at 3389 +/- 24 on the CCRL Blitz scale.
This comes from 440 games against 11 rated engines at 2'+1", with 1 thread and 128 MB hash.
It is our own test, not an official rating.

## UCI options

| Option | Default | Description |
|---|---|---|
| Hash | 256 | Transposition table size in MB, up to 65536 |
| Threads | 1 | Search threads, up to 256 |
| Ponder | false | Think on the opponent's time |
| MoveOverhead | 100 | Time kept back per move for delays, in ms |
| SyzygyPath | empty | Folder with the Syzygy tablebases |
| UCI_Chess960 | false | Play Chess960 |
| UseNNUE | true | Use the network. Set to false for the hand-crafted evaluation |
| EvalFile | embedded | Network file to use instead of the built-in one |
| Clear Hash | | Empties the transposition table |

## Building

Klystron needs make and clang. On Windows, use the CLANG64 shell of MSYS2.

```sh
git clone https://github.com/ShubhamPhapale/klystron.git
cd klystron
make
```

This builds for the CPU it runs on. For other machines, set `ARCH`, for example `make ARCH=x86-64-v3`.
Run `./klystron bench` to check the build. Version 3.0 gives 794368 nodes.

## Network

The network is trained only on Klystron's own self-play games.
`klystron datagen` writes the training positions and `train/train.sh` trains the network with bullet.

## Credits

- [Fathom](https://github.com/jdart1/Fathom) for Syzygy probing
- [bullet](https://github.com/jw1912/bullet) for network training
- Alexandru Moșoi, author of zurichess, for the quiet-labeled.epd positions used to tune the hand-crafted evaluation

## License

Klystron is released under the GNU General Public License v3. Fathom is under the MIT license.
