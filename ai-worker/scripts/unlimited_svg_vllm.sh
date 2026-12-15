#!/usr/bin/env bash
# SPDX-License-Identifier: Apache-2.0
# Serveur vLLM d'Unlimited-SVG (Linux / WSL), reglages du script officiel baidu/Unlimited-SVG.
# Lance au premier usage par le worker (`--vllm-start wsl.exe -d Ubuntu -e bash -lc <ce script>` ; pas de `--`,
# que argparse prend pour un separateur) et
# reste actif ensuite : arreter avec `pkill -f "vllm serve"` pour liberer la memoire GPU.
#
#   VENV        environnement vLLM (defaut ~/openstitch-ai/vllm-venv)
#   MODEL_DIR   dossier du modele sur le disque Linux (defaut ~/openstitch-ai/usvg-model) : via
#               /mnt (9P) le chargement depasse la memoire de WSL et le serveur est tue
#   PORT        port local (defaut 10000)
#   GPU_UTIL    part de la memoire GPU reservee (defaut 0.8)
#   MOE_BACKEND noyau MoE (defaut triton) : le choix automatique de vLLM 0.33 (FlashInfer CUTLASS)
#               n'a pas de noyau pour les RTX 50xx (sm_120) et echoue au demarrage
set -euo pipefail
VENV="${VENV:-$HOME/openstitch-ai/vllm-venv}"
MODEL_DIR="${MODEL_DIR:-$HOME/openstitch-ai/usvg-model}"
PORT="${PORT:-10000}"
GPU_UTIL="${GPU_UTIL:-0.8}"
MOE_BACKEND="${MOE_BACKEND:-triton}"

if pgrep -f "vllm serve .*--port $PORT" >/dev/null; then
    echo "vLLM deja actif sur le port $PORT" >&2
    exit 0
fi
CUDNN_LIB="$(ls -d "$VENV"/lib/python3*/site-packages/nvidia/cudnn/lib 2>/dev/null | head -1 || true)"
export LD_LIBRARY_PATH="${CUDNN_LIB}${LD_LIBRARY_PATH:+:$LD_LIBRARY_PATH}"
export CUDA_VISIBLE_DEVICES=0 VLLM_USE_V2_MODEL_RUNNER=0 TRITON_ALLOW_NON_CONSTEXPR_GLOBALS=1
exec "$VENV/bin/vllm" serve "$MODEL_DIR" \
    --served-model-name Unlimited-SVG --trust-remote-code \
    --no-enable-prefix-caching --mm-processor-cache-gb 0 \
    --limit-mm-per-prompt '{"image":1}' --max-model-len 32768 --max-num-seqs 1 \
    --gpu-memory-utilization "$GPU_UTIL" --moe-backend "$MOE_BACKEND" \
    --compilation-config '{"cudagraph_mode":"FULL_DECODE_ONLY","cudagraph_capture_sizes":[1,2,4,8]}' \
    --host 127.0.0.1 --port "$PORT"
