#!/bin/bash
set -euo pipefail
cd "$(dirname "$0")/.."
base="$HOME/.local/share/sheetsage-guitar"
mkdir -p "$base"
if ! command -v uv >/dev/null; then
    sudo apt-get update
    sudo apt-get install -y python3-venv ffmpeg libsndfile1
    python3 -m venv "$base/bootstrap"
    "$base/bootstrap/bin/pip" install uv
    export PATH="$base/bootstrap/bin:$PATH"
fi
uv venv --allow-existing --python 3.13 "$base/tab"
uv pip install --python "$base/tab/bin/python" torch torchaudio --index-url https://download.pytorch.org/whl/cpu
uv pip install --python "$base/tab/bin/python" numpy scipy librosa soundfile mir_eval mirdata pyyaml typer rich pyguitarpro demucs
uv venv --allow-existing --python 3.11 "$base/pitch"
uv pip install --python "$base/pitch/bin/python" basic-pitch 'setuptools<81' onnxruntime
"$base/pitch/bin/basic-pitch" --help >/dev/null
PYTHONPATH="$PWD/src" "$base/tab/bin/python" -m tabsampler.cli --help >/dev/null
