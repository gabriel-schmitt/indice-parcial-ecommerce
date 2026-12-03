#include "arvore_produtos.h"
#include "bptree.hpp"

#include <chrono>
#include <cstdio>
#include <new>
#include <stdexcept>

struct EntradaArvoreProduto {
    int id;
    Referencia referencia;

    bool operator<(const EntradaArvoreProduto &outra) const {
        return id < outra.id;
    }
    bool operator==(const EntradaArvoreProduto &outra) const {
        return id == outra.id;
    }
};

struct IndiceArvoreProdutos {
    BPTree<EntradaArvoreProduto> arvore;
    size_t quantidade;
    size_t ordem;

    explicit IndiceArvoreProdutos(size_t ordem_no)
        : arvore(ordem_no), quantidade(0), ordem(ordem_no) {}
};

/* Estima quantas chaves cabem em um no de 4 KiB. A implementacao aloca
   arrays para valores e ponteiros em todo no, inclusive folhas. */
static size_t calcular_ordem() {
    constexpr size_t pagina = 4096;
    const size_t metadados = sizeof(BPNode<EntradaArvoreProduto>);
    const size_t ponteiro = sizeof(BPNode<EntradaArvoreProduto> *);
    size_t melhor = 1;
    for (size_t ordem = 1; ordem < 1024; ++ordem) {
        const size_t valores = (2 * ordem + 1) * sizeof(EntradaArvoreProduto);
        const size_t filhos = (2 * ordem + 2) * ponteiro;
        if (metadados + valores + filhos > pagina)
            break;
        melhor = ordem;
    }
    return melhor;
}

static bool inserir_se_ativo(IndiceArvoreProdutos *indice,
                             const Produto &produto,
                             Referencia referencia) {
    if (produto.ativo != '1')
        return true;
    indice->arvore.insert(EntradaArvoreProduto{produto.id, referencia});
    ++indice->quantidade;
    return true;
}

extern "C" IndiceArvoreProdutos *criar_arvore_produtos(
    const BaseProdutos *base, size_t *tempo_us, size_t *quantidade) {
    if (!base || !base->dados || !base->ext)
        return nullptr;

    const auto inicio = std::chrono::steady_clock::now();
    IndiceArvoreProdutos *indice = nullptr;
    try {
        indice = new IndiceArvoreProdutos(calcular_ordem());

        /* leitura sequencial: um fseek por arquivo */
        if (base->total > 0 && seek64(base->dados, 0, SEEK_SET) != 0)
            throw std::runtime_error("Falha ao posicionar o arquivo principal");
        for (int i = 0; i < base->total; ++i) {
            Produto produto{};
            if (std::fread(&produto, sizeof(Produto), 1, base->dados) != 1)
                throw std::runtime_error("Falha ao ler produto do arquivo principal");
            inserir_se_ativo(indice, produto,
                             Referencia{AREA_PRINCIPAL, (int64_t)i * (int64_t)sizeof(Produto)});
        }

        if (base->total_ext > 0 && seek64(base->ext, 0, SEEK_SET) != 0)
            throw std::runtime_error("Falha ao posicionar o arquivo de extensao");
        for (int i = 0; i < base->total_ext; ++i) {
            Produto produto{};
            if (std::fread(&produto, sizeof(Produto), 1, base->ext) != 1)
                throw std::runtime_error("Falha ao ler produto do arquivo de extensao");
            inserir_se_ativo(indice, produto,
                             Referencia{AREA_EXTENSAO, (int64_t)i * (int64_t)sizeof(Produto)});
        }
    } catch (...) {
        delete indice;
        return nullptr;
    }

    const auto fim = std::chrono::steady_clock::now();
    if (tempo_us)
        *tempo_us = (size_t)std::chrono::duration_cast<std::chrono::microseconds>(fim - inicio).count();
    if (quantidade)
        *quantidade = indice->quantidade;
    return indice;
}

extern "C" void destruir_arvore_produtos(IndiceArvoreProdutos *indice) {
    delete indice;
}

extern "C" int buscar_arvore_produtos(const IndiceArvoreProdutos *indice,
                                       int id, Referencia *referencia,
                                       size_t *comparacoes) {
    if (comparacoes)
        *comparacoes = 0;
    if (!indice)
        return 0;

    const EntradaArvoreProduto chave{id, Referencia{AREA_NENHUMA, -1}};
    const EntradaArvoreProduto *encontrada = indice->arvore.search(chave, comparacoes);
    if (!encontrada)
        return 0;
    if (referencia)
        *referencia = encontrada->referencia;
    return 1;
}

extern "C" size_t ordem_arvore_produtos(const IndiceArvoreProdutos *indice) {
    return indice ? indice->ordem : 0;
}

extern "C" size_t altura_arvore_produtos(const IndiceArvoreProdutos *indice) {
    return indice ? indice->arvore.height() : 0;
}

extern "C" int inserir_arvore_produtos(IndiceArvoreProdutos *indice, int id,
                                       Referencia referencia) {
    if (!indice)
        return 0;
    if (indice->arvore.search(EntradaArvoreProduto{id, referencia}))
        return 0;
    indice->arvore.insert(EntradaArvoreProduto{id, referencia});
    ++indice->quantidade;
    return 1;
}

extern "C" int remover_arvore_produtos(IndiceArvoreProdutos *indice, int id) {
    if (!indice)
        return 0;
    if (!indice->arvore.erase(EntradaArvoreProduto{id, Referencia{AREA_NENHUMA, -1}}))
        return 0;
    --indice->quantidade;
    return 1;
}
