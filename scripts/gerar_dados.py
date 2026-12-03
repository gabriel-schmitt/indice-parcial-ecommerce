#!/usr/bin/env python3
"""Gera produtos.bin e acessos.bin a partir do CSV de eventos.

Uso:
    python3 scripts/gerar_dados.py                        # usa o CSV padrao
    python3 scripts/gerar_dados.py dados/outro.csv        # CSV alternativo

Com uv (instala pandas automaticamente):
    uv run --with pandas python3 scripts/gerar_dados.py
"""

import argparse
import struct
import sys
from pathlib import Path

import pandas as pd

SPAN_PRODUTOS = 48
SPAN_ACESSOS = 68
TAM_MARCA = 20
TAM_CATEGORIA = 42
TAM_TIPO = 11
TAM_HORA = 19
LINHAS_POR_BLOCO = 1_000_000

AREA_PRINCIPAL = 0
AREA_NENHUMA = 2

# elo = area (int) + offset (int64), sem padding
PRODUTO_FMT = "=iiiqc20s42sc"
PRODUTO_TAM = struct.calcsize(PRODUTO_FMT)
assert PRODUTO_TAM == 84, f"Produto deveria ter 84 bytes, tem {PRODUTO_TAM}"

ACESSO_FMT = "=iiiiiqc11s19sc"
ACESSO_TAM = struct.calcsize(ACESSO_FMT)
assert ACESSO_TAM == 60, f"Acesso deveria ter 60 bytes, tem {ACESSO_TAM}"

ELO_FMT = "=iq"
ELO_POS_ACESSO = 16
ELO_POS_PRODUTO = 8

PRODUTO = struct.Struct(PRODUTO_FMT)
ACESSO = struct.Struct(ACESSO_FMT)


def pad(texto, tam):
    if pd.isna(texto):
        return b" " * tam
    b = str(texto).encode("latin-1", errors="replace")[:tam]
    return b.ljust(tam, b" ")


def preco_centavos(valor):
    if pd.isna(valor):
        return 0
    return int(float(valor) * 100.0 + 0.5)


def gerar_produtos(produtos, caminho):
    ids_ordenados = sorted(produtos)
    total = len(ids_ordenados)

    with open(caminho, "wb", buffering=8 * 1024 * 1024) as f:
        for i, pid in enumerate(ids_ordenados):
            preco, marca, cat = produtos[pid]

            fim_bloco = min((i // SPAN_PRODUTOS + 1) * SPAN_PRODUTOS, total)
            if i + 1 < fim_bloco:
                elo_area, elo_offset = AREA_PRINCIPAL, (i + 1) * PRODUTO_TAM
            else:
                elo_area, elo_offset = AREA_NENHUMA, -1

            f.write(
                PRODUTO.pack(
                    pid, preco, elo_area, elo_offset, b"1",
                    pad(marca, TAM_MARCA), pad(cat, TAM_CATEGORIA), b"\n",
                )
            )

    print(f"  {caminho}: {total} produtos ({PRODUTO_TAM} bytes cada)")
    return total


def ler_blocos(csv_path):
    return pd.read_csv(
        csv_path,
        usecols=["event_time", "event_type", "product_id", "category_code", "brand", "price", "user_id"],
        dtype={"product_id": "int64", "user_id": "int64", "price": "float64"},
        chunksize=LINHAS_POR_BLOCO,
    )


def corrigir_ultimo_elo(caminho, tam, pos_elo, total):
    """O ultimo registro do arquivo encerra a cadeia do ultimo bloco."""
    with open(caminho, "r+b") as f:
        f.seek((total - 1) * tam + pos_elo)
        f.write(struct.pack(ELO_FMT, AREA_NENHUMA, -1))


def gerar_acessos(csv_path, caminho):
    """Um registro por evento, com id sequencial na ordem do CSV (ja ordenado pela chave).
    Le o CSV em blocos e acumula os produtos (ultimo preco, ultima marca nao vazia)."""
    produtos = {}
    i = 0

    with open(caminho, "wb", buffering=8 * 1024 * 1024) as f:
        for bloco in ler_blocos(csv_path):
            colunas = zip(
                bloco["product_id"], bloco["user_id"], bloco["price"], bloco["event_type"],
                bloco["event_time"], bloco["brand"], bloco["category_code"],
            )
            for pid, uid, preco_bruto, tipo, hora, marca, cat in colunas:
                preco = preco_centavos(preco_bruto)
                marca = "" if pd.isna(marca) else marca
                cat = "" if pd.isna(cat) else cat

                p = produtos.get(pid)
                if p is None:
                    produtos[pid] = [preco, marca, cat]
                else:
                    p[0] = preco
                    if marca:
                        p[1] = marca

                fim_bloco = (i // SPAN_ACESSOS + 1) * SPAN_ACESSOS
                if i + 1 < fim_bloco:
                    elo_area, elo_offset = AREA_PRINCIPAL, (i + 1) * ACESSO_TAM
                else:
                    elo_area, elo_offset = AREA_NENHUMA, -1

                f.write(
                    ACESSO.pack(
                        i + 1, pid, uid, preco, elo_area, elo_offset, b"1",
                        pad(tipo, TAM_TIPO), pad(str(hora)[:TAM_HORA], TAM_HORA), b"\n",
                    )
                )
                i += 1
            print(f"  {i} acessos")

    if i:
        corrigir_ultimo_elo(caminho, ACESSO_TAM, ELO_POS_ACESSO, i)
    print(f"  {caminho}: {i} acessos ({ACESSO_TAM} bytes cada)")
    return produtos


def main():
    parser = argparse.ArgumentParser(description="Gera produtos.bin a partir do CSV")
    parser.add_argument("csv", nargs="?", default="dados/2019-Oct-200k.csv")
    args = parser.parse_args()

    csv_path = Path(args.csv)
    if not csv_path.exists():
        print(f"erro: {csv_path} nao encontrado", file=sys.stderr)
        sys.exit(1)

    print(f"lendo {csv_path} em blocos de {LINHAS_POR_BLOCO} linhas ...")
    produtos = gerar_acessos(csv_path, "acessos.bin")
    gerar_produtos(produtos, "produtos.bin")
    print("pronto (o programa C recria os .idx e os .ovf ao abrir)")


if __name__ == "__main__":
    main()
