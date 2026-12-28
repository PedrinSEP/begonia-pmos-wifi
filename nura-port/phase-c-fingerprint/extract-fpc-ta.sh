#!/bin/sh
# extract-fpc-ta.sh — Extrai localmente a TA FPC1511 da partição vendor do próprio aparelho
#
# Uso (no Xiaomi Redmi Note 8 Pro / xiaomi-begonia, como root):
#   sudo ./extract-fpc-ta.sh [--force] [CAMINHO_OPCIONAL_TA]
#
# Comportamento seguro (somente leitura na partição vendor):
#   1. Verifica se /vendor/thh/ta/7778c03fc30c4dd0a319ea29643d4d4b.ta já existe
#      (ou usa CAMINHO_OPCIONAL_TA se fornecido).
#   2. Caso não exista montado, monta /dev/disk/by-partlabel/vendor em modo
#      somente leitura (-o ro,nosuid,nodev,noexec) em um diretório temporário,
#      copia o arquivo e desmonta automaticamente via trap.
#   3. Valida o cabeçalho ELF 32-bit ARM do arquivo antes de instalar em:
#      /var/lib/begonia-fp/fpc-ta.elf (permissão 0600, diretório 0700, root:root).
#   4. Nunca envia, compartilha ou faz commit do blob proprietário.

set -eu

TA_REL="thh/ta/7778c03fc30c4dd0a319ea29643d4d4b.ta"
DEFAULT_VENDOR_TA="/vendor/${TA_REL}"
VENDOR_PART="/dev/disk/by-partlabel/vendor"
DEST_DIR="/var/lib/begonia-fp"
DEST_FILE="${DEST_DIR}/fpc-ta.elf"

FORCE=0
CUSTOM_SRC=""

for arg in "$@"; do
    case "$arg" in
        -f|--force)
            FORCE=1
            ;;
        -h|--help)
            sed -n '2,18p' "$0" | sed 's/^# \{0,1\}//'
            exit 0
            ;;
        -*)
            echo "Erro: opção desconhecida: $arg" >&2
            exit 2
            ;;
        *)
            if [ -n "$CUSTOM_SRC" ]; then
                echo "Erro: informe apenas um caminho de origem." >&2
                exit 2
            fi
            CUSTOM_SRC="$arg"
            ;;
    esac
done

if [ "$(id -u)" -ne 0 ]; then
    echo "Erro: execute como root (ex.: sudo $0)." >&2
    exit 1
fi

if [ -f "$DEST_FILE" ] && [ "$FORCE" -ne 1 ]; then
    echo "OK: ${DEST_FILE} já existe (use --force para sobrescrever)."
    ls -la "$DEST_FILE"
    exit 0
fi

TMP_MNT=""
cleanup() {
    if [ -n "$TMP_MNT" ]; then
        if mountpoint -q "$TMP_MNT" 2>/dev/null; then
            umount "$TMP_MNT" 2>/dev/null || true
        fi
        rmdir "$TMP_MNT" 2>/dev/null || true
    fi
}
trap cleanup EXIT INT TERM

SRC_FILE=""

if [ -n "$CUSTOM_SRC" ]; then
    if [ ! -r "$CUSTOM_SRC" ]; then
        echo "Erro: arquivo informado não encontrado ou ilegível: $CUSTOM_SRC" >&2
        exit 1
    fi
    SRC_FILE="$CUSTOM_SRC"
elif [ -r "$DEFAULT_VENDOR_TA" ]; then
    echo "Encontrado em /vendor já montado: ${DEFAULT_VENDOR_TA}"
    SRC_FILE="$DEFAULT_VENDOR_TA"
elif [ -b "$VENDOR_PART" ]; then
    TMP_MNT="$(mktemp -d /tmp/begonia-vendor-ro.XXXXXX)"
    echo "Montando ${VENDOR_PART} em modo somente leitura (${TMP_MNT})..."
    mount -o ro,nosuid,nodev,noexec "$VENDOR_PART" "$TMP_MNT"
    CANDIDATE="${TMP_MNT}/${TA_REL}"
    if [ ! -r "$CANDIDATE" ]; then
        echo "Erro: TA não encontrada em ${CANDIDATE}." >&2
        exit 1
    fi
    SRC_FILE="$CANDIDATE"
else
    echo "Erro: ${DEFAULT_VENDOR_TA} não existe e ${VENDOR_PART} não foi encontrado." >&2
    echo "Dica: monte sua partição vendor em modo somente leitura ou passe o caminho do .ta como argumento." >&2
    exit 1
fi

# Verificação básica do cabeçalho ELF 32-bit (magic 7f 45 4c 46 + EI_CLASS=01)
MAGIC_HEX="$(od -An -tx1 -N5 "$SRC_FILE" | tr -d ' \n\t')"
if [ "$MAGIC_HEX" != "7f454c4601" ]; then
    echo "Erro: ${SRC_FILE} não parece ser um ELF 32-bit válido (cabeçalho: ${MAGIC_HEX})." >&2
    exit 1
fi

install -d -m 0700 -o root -g root "$DEST_DIR"
install -m 0600 -o root -g root "$SRC_FILE" "$DEST_FILE"

echo "Sucesso: TA instalada em ${DEST_FILE} (0600 root:root)."
ls -la "$DEST_FILE"
if command -v sha256sum >/dev/null 2>&1; then
    sha256sum "$DEST_FILE"
fi
