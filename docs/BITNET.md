# Local BitNet models

Soma Models supports a compatible [BitNet.cpp](https://github.com/microsoft/BitNet) `llama-server` as a CPU-only managed runtime. Choose the executable and a readable GGUF model in Models, select the appropriate role, set Device to CPU, and use Start. Soma owns the authenticated loopback process; no separately started service or cloud fallback is required. Save independent profiles for the different models.

| Model | Role | Pooling |
| --- | --- | --- |
| [BitNet embedding 270M](https://huggingface.co/microsoft/bitnet-embedding-270m/tree/5f1c2fd19f37ca653a3d719c8ee6cc1895f4b64f) | Embeddings (640 dimensions) | Last token |
| [BitNet embedding 0.6B](https://huggingface.co/microsoft/bitnet-embedding-0.6b/tree/16176d108561b62e3d6f2b558587afe1140b413f) | Embeddings (1,024 dimensions) | Last token |
| [BitNet b1.58 2B 4T GGUF](https://huggingface.co/microsoft/bitnet-b1.58-2B-4T-gguf) | Conversational generation only | Not applicable |

Choose the pooling documented by the model in Models → Advanced, or set `embedding_pooling` to `last` in a CLI model profile. Each pooling mode has a distinct local memory fingerprint; changing the mode requires binding the corresponding index. Do not mix vectors from different embedding configurations.

## Local qualification

BitNet.cpp revision `0b341e582afbf9e1011f24744b554c96a3477eb5` and the pinned llama.cpp submodule `390c307752ab78fd8189f359d6954c9ba1be74af` were built as CPU-only binaries. Actual Soma model startup, authenticated inference, post-inference health and owned shutdown passed for both embedding models. A small four-query OBS-related retrieval fixture ranked the correct passage first on 3/4 (270M) and 4/4 (0.6B) raw inputs; using the models' query/passage prefixes in a separate direct endpoint assay ranked 4/4 for both. Soma's local index currently embeds raw text, so those prefixed scores do not qualify its index. The 0.6B raw option is the better choice on this fixture, not a general retrieval ranking.

The published 2B I2_S file at revision `a1f2f1c765812aa8af3f6eda4a313707064bba15` lacks `tokenizer.ggml.pre` and contains a chat template different from the [official tokenizer configuration](https://huggingface.co/microsoft/bitnet-b1.58-2B-4T/blob/main/tokenizer_config.json). A local derived copy with the official chat template, verified `llama-bpe` pre-tokenizer and EOT 128009 retains all 332 tensor descriptors and every byte of the original tensor payload. That copy gives a coherent greeting through Soma's actual managed model path, but still fails precise classification and concise summarization. It is not qualified for Stagehand tool selection, automation or structured control. The original weights remain untouched. No derivative model is distributed with the plugin.

These are local CPU checks on Ryzen 7 7700; they do not establish sustained broadcasting performance or model superiority. GPU offload, mixed media embedding and hosted CI are separate qualifications.
