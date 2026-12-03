#include "hash_acessos.h"

#include <chrono>
#include <cstdint>
#include <cstdlib>
#include <new>
#include <memory>
#include <vector>

struct NoReferenciaAcesso {
    Referencia referencia;
    NoReferenciaAcesso *proximo;
};

/* Cada no da lista de colisoes representa uma chave distinta. A lista de
   referencias guarda todos os acessos associados a essa chave. */
struct NoChaveHash {
    int produto;
    NoReferenciaAcesso *referencias;
    NoChaveHash *proximo;
};

struct HashAcessos {
    NoChaveHash **buckets;
    size_t quantidade_buckets;
    size_t quantidade_registros;
    size_t quantidade_chaves;
    size_t colisoes;
    size_t maior_lista_colisoes;

    explicit HashAcessos(size_t n)
        : buckets(new NoChaveHash *[n]()), quantidade_buckets(n),
          quantidade_registros(0), quantidade_chaves(0), colisoes(0),
          maior_lista_colisoes(0) {}

    ~HashAcessos() {
        for (size_t i = 0; i < quantidade_buckets; ++i) {
            NoChaveHash *chave = buckets[i];
            while (chave) {
                NoChaveHash *proxima_chave = chave->proximo;
                NoReferenciaAcesso *ref = chave->referencias;
                while (ref) {
                    NoReferenciaAcesso *proxima_ref = ref->proximo;
                    delete ref;
                    ref = proxima_ref;
                }
                delete chave;
                chave = proxima_chave;
            }
        }
        delete[] buckets;
    }
};

static bool primo(size_t n) {
    if (n < 2) return false;
    if (n % 2 == 0) return n == 2;
    for (size_t d = 3; d <= n / d; d += 2)
        if (n % d == 0) return false;
    return true;
}

static size_t proximo_primo(size_t n) {
    if (n <= 17) return 17;
    if (n % 2 == 0) ++n;
    while (!primo(n)) n += 2;
    return n;
}

static size_t hash_int(int chave, size_t modulo) {
    std::uint32_t x = static_cast<std::uint32_t>(chave);
    x ^= x >> 16;
    x *= 0x7feb352dU;
    x ^= x >> 15;
    x *= 0x846ca68bU;
    x ^= x >> 16;
    return static_cast<size_t>(x) % modulo;
}

static bool ler_acesso_fisico(BaseAcessos *base, int indice, Acesso *acesso) {
    FILE *arquivo = indice < base->total ? base->dados : base->ext;
    int posicao = indice < base->total ? indice : indice - base->total;
    if (::fseek(arquivo, static_cast<long>(posicao) *
                              static_cast<long>(sizeof(Acesso)), SEEK_SET) != 0)
        return false;
    return ::fread(acesso, sizeof(Acesso), 1, arquivo) == 1;
}

static Referencia referencia_acesso_fisico(BaseAcessos *base, int indice) {
    if (indice < base->total)
        return Referencia{AREA_PRINCIPAL, indice * static_cast<int>(sizeof(Acesso))};
    return Referencia{AREA_EXTENSAO, (indice - base->total) *
                                      static_cast<int>(sizeof(Acesso))};
}

static void inserir(HashAcessos *hash, int produto, Referencia referencia) {
    const size_t pos = hash_int(produto, hash->quantidade_buckets);
    NoChaveHash *chave = hash->buckets[pos];
    size_t tamanho_lista = 0;

    while (chave && chave->produto != produto)
        chave = chave->proximo;

    if (chave) {
        chave->referencias = new NoReferenciaAcesso{referencia, chave->referencias};
        ++hash->quantidade_registros;
        return;
    }

    /* Uma colisao so ocorre quando uma chave diferente ocupa um bucket
       que ja contem outra chave. Repeticoes da mesma chave nao contam. */
    if (hash->buckets[pos] != nullptr)
        ++hash->colisoes;
    std::unique_ptr<NoReferenciaAcesso> nova_referencia(
        new NoReferenciaAcesso{referencia, nullptr});
    std::unique_ptr<NoChaveHash> nova_chave(
        new NoChaveHash{produto, nova_referencia.get(), hash->buckets[pos]});
    nova_referencia.release();
    hash->buckets[pos] = nova_chave.release();
    ++hash->quantidade_chaves;
    ++hash->quantidade_registros;

    for (NoChaveHash *n = hash->buckets[pos]; n; n = n->proximo)
        ++tamanho_lista;
    if (tamanho_lista > hash->maior_lista_colisoes)
        hash->maior_lista_colisoes = tamanho_lista;
}

extern "C" HashAcessos *criar_hash_acessos(
    BaseAcessos *base, size_t *tempo_us, size_t *quantidade,
    size_t *quantidade_buckets, size_t *colisoes, size_t *maior_lista) {
    if (!base || !base->dados || !base->ext)
        return nullptr;

    const auto inicio = std::chrono::steady_clock::now();
    size_t ativos = 0;
    const int total_fisico = base->total + base->total_ext;

    for (int i = 0; i < total_fisico; ++i) {
        Acesso acesso{};
        if (!ler_acesso_fisico(base, i, &acesso)) return nullptr;
        if (acesso.ativo == '1') ++ativos;
    }

    /* Fator de carga alvo proximo de 2: reduz memoria sem deixar as listas
       de colisoes crescerem demais para distribuicoes razoaveis. */
    const size_t buckets = proximo_primo(ativos / 2 + 1);
    HashAcessos *hash = nullptr;
    try {
        hash = new HashAcessos(buckets);
        for (int i = 0; i < total_fisico; ++i) {
            Acesso acesso{};
            if (!ler_acesso_fisico(base, i, &acesso)) {
                delete hash;
                return nullptr;
            }
            if (acesso.ativo != '1') continue;
            inserir(hash, acesso.produto, referencia_acesso_fisico(base, i));
        }
    } catch (...) {
        delete hash;
        return nullptr;
    }

    const auto fim = std::chrono::steady_clock::now();
    if (tempo_us)
        *tempo_us = static_cast<size_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(fim - inicio).count());
    if (quantidade) *quantidade = hash->quantidade_registros;
    if (quantidade_buckets) *quantidade_buckets = hash->quantidade_buckets;
    if (colisoes) *colisoes = hash->colisoes;
    if (maior_lista) *maior_lista = hash->maior_lista_colisoes;
    return hash;
}

extern "C" void destruir_hash_acessos(HashAcessos *hash) {
    delete hash;
}

extern "C" int buscar_hash_acessos(
    const HashAcessos *hash, int id_produto, Referencia **refs,
    size_t *quantidade, size_t *comparacoes) {
    if (!hash || !refs || !quantidade || !comparacoes)
        return 0;

    *refs = nullptr;
    *quantidade = 0;
    *comparacoes = 0;

    const size_t pos = hash_int(id_produto, hash->quantidade_buckets);
    NoChaveHash *chave = hash->buckets[pos];
    while (chave) {
        ++(*comparacoes);
        if (chave->produto == id_produto) break;
        chave = chave->proximo;
    }
    if (!chave) return 1;

    std::vector<Referencia> encontrados;
    for (NoReferenciaAcesso *ref = chave->referencias; ref; ref = ref->proximo)
        encontrados.push_back(ref->referencia);
    if (encontrados.empty()) return 1;

    Referencia *resultado = static_cast<Referencia *>(
        std::malloc(encontrados.size() * sizeof(Referencia)));
    if (!resultado) return 0;
    for (size_t i = 0; i < encontrados.size(); ++i)
        resultado[i] = encontrados[i];

    *refs = resultado;
    *quantidade = encontrados.size();
    return 1;
}

extern "C" void liberar_refs_hash(Referencia *refs) {
    std::free(refs);
}
