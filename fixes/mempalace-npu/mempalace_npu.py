"""Local add-on: ``embedding_device = "npu"`` runs mempalace's MiniLM on the Intel NPU.

Loaded by ``mempalace_npu.pth`` at interpreter start. It patches
``mempalace.embedding`` only once that module is imported, so mempalace upgrades
(pip) keep it. Vectors are identical to CPU (cosine >= 0.99999) and the EF name
stays ``default``, so no ``repair rebuild-index``. Any failure falls back to the
stock CPU path: this file must never break mempalace.
"""

import importlib.abc
import importlib.util
import logging
import os
import sys

TARGET = "mempalace.embedding"
logger = logging.getLogger("mempalace_npu")


class _OpenVINOSession:
    """ORT-like ``run()`` over MiniLM compiled for a fixed [32, 256] shape.

    chromadb's ``_forward`` already pads every document to 256 tokens and sends
    at most 32 per call, so only short batches need extra rows. The compiled
    blob is cached: the NPU compile (~12 s) is paid once.
    """

    BATCH, SEQ = 32, 256

    def __init__(self, path, device):
        import openvino as ov

        core = ov.Core()
        core.set_property({"CACHE_DIR": os.path.expanduser("~/.cache/mempalace/openvino")})
        model = core.read_model(path)
        model.reshape({i.get_any_name(): [self.BATCH, self.SEQ] for i in model.inputs})
        self._req = core.compile_model(model, device).create_infer_request()

    def run(self, _output_names, feed):
        import numpy as np

        n, seq = feed["input_ids"].shape
        assert n <= self.BATCH and seq == self.SEQ, (n, seq)
        padded = {k: np.pad(v, ((0, self.BATCH - n), (0, 0))) for k, v in feed.items()}
        return [self._req.infer(padded)[0][:n]]


def _patch(E):
    from functools import cached_property

    orig_resolve, orig_get = E._resolve_providers, E.get_embedding_function
    cache = {}

    def _resolve_providers(device, model=None):
        if (device or "").strip().lower() == "npu":  # OpenVINO, not an ORT provider
            return (["CPUExecutionProvider"], "npu")
        return orig_resolve(device, model)

    def get_embedding_function(device=None, model=None):
        if device is None or model is None:
            from mempalace.config import MempalaceConfig

            cfg = MempalaceConfig()
            device = cfg.embedding_device if device is None else device
            model = cfg.embedding_model if model is None else model
        if (device or "").strip().lower() != "npu" or model in ("embeddinggemma", "openai-compat"):
            return orig_get(device, model)
        if model not in cache:
            base = E._build_ef_class()

            class _NPU(base):
                @cached_property
                def model(self):
                    path = os.path.join(self.DOWNLOAD_PATH, self.EXTRACTED_FOLDER_NAME, "model.onnx")
                    try:
                        return _OpenVINOSession(path, "NPU")
                    except Exception:
                        logger.warning("NPU unavailable; using CPU", exc_info=True)
                        return super().model

            cache[model] = _NPU(
                preferred_providers=["CPUExecutionProvider"],
                intra_op_num_threads=E._resolve_intra_op_threads(),
            )
        return cache[model]

    E._resolve_providers = _resolve_providers
    E.get_embedding_function = get_embedding_function


class _Hook(importlib.abc.MetaPathFinder):
    def find_spec(self, name, path, target=None):
        if name != TARGET:
            return None
        sys.meta_path.remove(self)
        spec = importlib.util.find_spec(name)
        if spec is None:
            return None
        exec_module = spec.loader.exec_module

        def exec_then_patch(module):
            exec_module(module)
            try:
                _patch(module)
            except Exception:
                logger.warning("mempalace_npu patch failed; mempalace stays on CPU", exc_info=True)

        spec.loader.exec_module = exec_then_patch
        return spec


if not any(isinstance(f, _Hook) for f in sys.meta_path):
    sys.meta_path.insert(0, _Hook())
