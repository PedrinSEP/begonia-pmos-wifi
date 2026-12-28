# Empacotamento Reproduzível — Fastboot & TWRP (`xiaomi-begonia`)

[build-zips.sh](build-zips.sh) gera dois pacotes prontos para distribuição a partir dos artefatos de build (`boot.img`, `vbmeta.img`, `xiaomi-begonia.img` opcional e módulos `.ko.zst`):

1. **`begonia-pmos-fastboot-YYYY-MM-DD.zip`** — inclui `boot.img`, `vbmeta.img` (`AVB flags=2`), `xiaomi-begonia.img` (quando informado), `extra-modules/`, `flash.sh` (Linux/macOS), `flash.bat` (Windows) e `SHA256SUMS`.
2. **`begonia-pmos-twrp-YYYY-MM-DD.zip`** — inclui `update-binary` em shell com verificação de aparelho (`begonia`/`begoniain`/`xiaomi-begonia`), `boot.img`, `vbmeta.img` e `SHA256SUMS`.

```bash
# Testar sem gerar arquivos
./packaging/build-zips.sh --dry-run

# Gerar os dois zips
./packaging/build-zips.sh \
  --boot /caminho/boot.img \
  --vbmeta /caminho/vbmeta.img \
  --rootfs /caminho/xiaomi-begonia.img \
  --modules-dir ~/pmos-begonia-build/compiled-staging \
  --out ./dist
```

> **English:** `build-zips.sh` builds reproducible **fastboot** (`flash.sh` + `flash.bat` + `SHA256SUMS`) and **TWRP** (device-checked shell `update-binary`) zips from your compiled `boot.img`, `vbmeta.img` (`flags=2`), optional `xiaomi-begonia.img`, and `.ko.zst` modules.
