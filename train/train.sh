#!/bin/sh
# Trains a network on a machine with an NVIDIA GPU, such as Colab's T4.
#   sh train.sh <data> [superbatches] [wdl]
# The data is datagen's text output, or a .bin from bullet-utils convert and shuffle.
# The network ends up in checkpoints/klystron-<n>/quantised.bin.
set -e
cd "$(dirname "$0")"
DATA=$1
[ -f "$DATA" ] || { echo "usage: sh train.sh <data> [superbatches] [wdl]"; exit 1; }

if ! command -v cargo >/dev/null; then
    curl -sSf https://sh.rustup.rs | sh -s -- -y
    . "$HOME/.cargo/env"
fi

case "$DATA" in
*.bin) ;;
*)
    # bullet-utils converts and shuffles the data. Same commit as Cargo.toml.
    if [ ! -x bullet/target/release/bullet-utils ]; then
        [ -d bullet ] || git clone https://github.com/jw1912/bullet bullet
        git -C bullet checkout d8a6bee2654fa47c2ac826a5562d72287d703016
        cargo build -r --manifest-path bullet/Cargo.toml -p bullet-utils
    fi
    UTILS=bullet/target/release/bullet-utils
    $UTILS convert --from text --input "$DATA" --output data-unshuffled.bin
    $UTILS shuffle --input data-unshuffled.bin --output data.bin --mem-used-mb 4000
    rm data-unshuffled.bin
    DATA=data.bin
    ;;
esac

export CUDA_PATH=${CUDA_PATH:-/usr/local/cuda}
cargo run -r --features cuda -- "$DATA" "${2:-10}" "${3:-0.4}"
