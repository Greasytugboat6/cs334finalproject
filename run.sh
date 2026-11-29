#!/bin/sh
set -eu

project_dir=$(CDPATH= cd -- "$(dirname -- "$0")" && pwd)

if [ "$#" -gt 1 ]; then
    echo "Usage: $0 [config.toml]" >&2
    exit 2
fi

config_path=${1:-"$project_dir/config.toml"}
config_path=$(realpath -- "$config_path")

cd "$project_dir"
cmake -S . -B build
cmake --build build --parallel
exec ./build/procedural_kitbasher "$config_path"