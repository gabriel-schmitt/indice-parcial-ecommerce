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

/* Le o arquivo inteiro em sequencia (um fseek so) e insere os ativos. */
static bool inserir_arquivo(HashAcessos *hash, FILE *arquivo, int total,
                            Area area);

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

static bool inserir_arquivo(HashAcessos *hash, FILE *arquivo, int total,
                            Area area) {
    if (total == 0)
        return true;
    if (seek64(arquivo, 0, SEEK_SET) != 0)
        return false;
    for (int i = 0; i < total; ++i) {
        Acesso acesso{};
        if (::fread(&acesso, sizeof(Acesso), 1, arquivo) != 1)
            return false;
        if (acesso.ativo == '1')
            inserir(hash, acesso.produto,
                    Referencia{area, static_cast<int64_t>(i) * static_cast<int64_t>(sizeof(Acesso))});
    }
    return true;
}

extern "C" HashAcessos *criar_hash_acessos(
    BaseAcessos *base, size_t *tempo_us, size_t *quantidade,
    size_t *quantidade_buckets, size_t *colisoes, size_t *maior_lista) {
    if (!base || !base->dados || !base->ext)
        return nullptr;

    const auto inicio = std::chrono::steady_clock::now();
    const size_t total_fisico = static_cast<size_t>(base->total + base->total_ext);

    /* Fator de carga alvo proximo de 2 (registros / buckets): reduz memoria
       sem deixar as listas de colisoes crescerem demais. O tamanho usa o
       total fisico, para ler o arquivo uma vez so. */
    const size_t buckets = proximo_primo(total_fisico / 2 + 1);
    HashAcessos *hash = nullptr;
    try {
        hash = new HashAcessos(buckets);
        if (!inserir_arquivo(hash, base->dados, base->total, AREA_PRINCIPAL) ||
            !inserir_arquivo(hash, base->ext, base->total_ext, AREA_EXTENSAO)) {
            delete hash;
            return nullptr;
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

extern "C" void inserir_hash_acessos(HashAcessos *hash, int id_produto, Referencia referencia) {
    if (hash)
        inserir(hash, id_produto, referencia);
}

extern "C" int remover_hash_acessos(HashAcessos *hash, int id_produto, Referencia referencia) {
    if (!hash)
        return 0;

    const size_t pos = hash_int(id_produto, hash->quantidade_buckets);
    NoChaveHash **ligacao = &hash->buckets[pos];
    while (*ligacao && (*ligacao)->produto != id_produto)
        ligacao = &(*ligacao)->proximo;
    NoChaveHash *chave = *ligacao;
    if (!chave)
        return 0;

    NoReferenciaAcesso **ref_ligacao = &chave->referencias;
    while (*ref_ligacao && !((*ref_ligacao)->referencia.area == referencia.area &&
                             (*ref_ligacao)->referencia.offset == referencia.offset))
        ref_ligacao = &(*ref_ligacao)->proximo;
    NoReferenciaAcesso *ref = *ref_ligacao;
    if (!ref)
        return 0;

    *ref_ligacao = ref->proximo;
    delete ref;
    --hash->quantidade_registros;

    if (!chave->referencias) {
        *ligacao = chave->proximo;
        delete chave;
        --hash->quantidade_chaves;
        if (hash->buckets[pos] != nullptr)
            --hash->colisoes;
    }
    return 1;
}
