# Trabalho II — Índices em memória: relatório de benchmark

Algoritmos e Estruturas de Dados II. Índices para os arquivos de dados do
Trabalho I (produtos e acessos de um e-commerce).

## 1. Dados

Dataset: [eCommerce behavior data from multi category store](https://www.kaggle.com/datasets/mkechinov/ecommerce-behavior-data-from-multi-category-store),
arquivo de outubro de 2019 (`2019-Oct.csv`, 5,4 GB).

| arquivo | registros | tamanho do registro | tamanho |
|---|---|---|---|
| `produtos.bin` | 166.794 | 84 bytes | 14,0 MB |
| `acessos.bin` | 42.448.764 | 60 bytes | 2.546,9 MB |

Os dois arquivos são sequenciais, de registros de tamanho fixo, ordenados pela
chave (`produtos.id` e `acessos.id`), com área de extensão de 64 registros.
Cada um tem um índice parcial em arquivo, com uma entrada por bloco de uma
página de 4 KB: 48 registros por bloco em produtos (3.475 entradas) e 68 em
acessos (624.247 entradas). Os offsets são de 64 bits, porque `acessos.bin`
passa de 2 GiB.

## 2. Índices em memória

### 2.1 Árvore B+ sobre `produtos.id`

- **Ordem 83**: nós com até 165 chaves e 166 filhos. A ordem sai do tamanho da
  página: cada nó reserva `2·ordem + 1` entradas de 16 bytes (`id` e
  referência) e `2·ordem + 2` ponteiros de 8 bytes, mais 48 bytes de
  cabeçalho, o que dá 4.064 bytes. A ordem 84 já passaria de 4 KB.
- Os endereços dos registros (área e offset de 64 bits) ficam só nas folhas,
  ligadas em lista. Os nós internos guardam separadores e ponteiros.
- Altura 3 com 166.794 produtos. A busca em cada nó é binária.
- **Modificação incremental**: inserção com divisão de nós e remoção com
  empréstimo ou fusão de irmãos (ocupação mínima = ordem, exceto a raiz).
  Verificada contra `std::set`, com checagem das invariantes da árvore, nas
  ordens 2, 3, 5 e 83.

### 2.2 Tabela hash sobre `acessos.produto`

- Coluna escolhida: o produto acessado, que se repete (um produto tem muitos
  acessos) e não é a chave de ordenação do arquivo.
- **Resolução de colisões: encadeamento separado em dois níveis.** Cada bucket
  guarda uma lista de chaves distintas (produtos que caíram no mesmo bucket), e
  cada chave guarda a lista dos endereços de todos os seus acessos.
- Função de hash: mistura de bits de 32 bits (duas multiplicações e três
  xor-shifts) módulo um número primo.
- Tamanho: o menor primo ≥ `registros / 2 + 1`, ou seja, fator de carga em
  torno de 2 acessos por bucket. Com 42,4 M de registros são 21.224.389 buckets.
- **Modificação incremental**: inserir uma referência na lista da chave e
  remover uma referência (e a chave, se a lista esvaziar).

## 3. Metodologia

- Programa em C/C++ (`make`), compilado com `-O2` (gcc/g++ 13.3, C++17).
- O tempo de cada operação é medido dentro do próprio programa
  (`src/timer.c`, relógio monotônico). As consultas curtas são repetidas e
  mostra-se a média.
- Consultas por id de produto: cinco ids (primeiro, 1/3, mediana, último e um
  inexistente) mais a média de 2.000 ids aleatórios existentes. Cada consulta
  usa o índice parcial, a pesquisa binária direto no arquivo e a B+; as três
  leem o registro do arquivo.
- Consultas por produto nos acessos: cinco produtos (o mais acessado, o de
  frequência mediana, o menos acessado, um aleatório e um inexistente),
  comparando a tabela hash com a busca exaustiva (varredura sequencial dos
  dois arquivos). A hash é repetida 20 vezes (3 para o produto mais acessado) e
  a varredura 3 vezes.
- Em todas as comparações o programa confere que os métodos devolvem o mesmo
  resultado.
- A criação dos índices é repetida (5 vezes para a B+, 3 para a hash) e
  reporta-se a mediana.
- Inclusão e remoção: o benchmark roda numa cópia dos arquivos. Cada operação é
  medida com a recriação completa do índice e, quando possível, com a
  modificação incremental.

### Ambiente

| item | valor |
|---|---|
| CPU | Intel Core Ultra 7 155U, 14 threads, 12 MiB de L3 |
| memória | 30 GiB |
| disco | NVMe (SK hynix HFS512GEJ4X113N) |
| sistema | Ubuntu, kernel Linux 7.0.0-38 |
| compilador | gcc/g++ 13.3.0, `-O2` |
| perfil de energia | `performance` (EPP `performance`, turbo ligado) |
| alimentação | bateria (o sistema marcava descarregando, sem carregador) |
| cache de página | quente: os arquivos cabem na RAM. Não foi confirmado se o cache foi limpo antes da rodada |

## 4. Resultados

Todos os valores vêm de uma única rodada do benchmark sobre os dados completos
(seção 1).

### 4.1 Criação dos índices em memória

| índice | tempo | memória |
|---|---|---|
| B+ (produtos) | 7,98 ms (mediana de 5; 1ª execução 7,95 ms) | +8,2 MB |
| hash (acessos) | 3,39 s (mediana de 3; 1ª execução 3,11 s) | +1.462 MB |

A hash tem 628 colisões (chaves distintas no mesmo bucket) e a maior lista de
chaves de um bucket tem 3 elementos.

### 4.2 Consultas por id de produto (arquivo × memória)

Tempo médio de uma consulta, em microssegundos.

| consulta | índice parcial | pesquisa binária | B+ |
|---|---|---|---|
| primeiro | 0,11 | 4,36 | 0,12 |
| 1/3 | 1,95 | 4,73 | 0,13 |
| mediana | 2,77 | 4,81 | 0,13 |
| último | 4,82 | 5,40 | 0,14 |
| inexistente | 4,82 | 5,39 | 0,016 |
| média de 2.000 aleatórios | 3,33 | 6,04 | 0,95 |

Registros lidos do arquivo: índice parcial de 1 a 42 (percorre a cadeia do
bloco), pesquisa binária de 16 a 18, B+ 1 (0 quando o id não existe).

### 4.3 Consultas por produto nos acessos (busca exaustiva × hash)

| consulta | acessos do produto | hash | busca exaustiva | ganho da hash |
|---|---|---|---|---|
| mais acessado | 139.673 | 105,7 ms | 652,4 ms | 6× |
| frequência mediana | 27 | 14,4 µs | 660,8 ms | ≈ 46.000× |
| aleatório | 116 | 52,0 µs | 639,3 ms | ≈ 12.000× |
| menos acessado | 1 | 0,42 µs | 638,8 ms | ≈ 1,5 milhão × |
| inexistente | 0 | 0,052 µs | 631,2 ms | ≈ 12 milhões × |

A busca exaustiva lê os 42.448.764 registros em todas as consultas. A hash
percorre 1 posição da lista de chaves do bucket e lê só os registros do produto.

### 4.4 Inclusão e remoção: recriar × modificar o índice

| operação | recriar o índice | modificar o índice |
|---|---|---|
| inserir 1 produto (B+) | 8,63 ms | 0,4 µs |
| remover 1 produto (B+) | 8,71 ms | 0,3 µs |
| inserir 1 acesso (hash) | 2,83 s | 0,6 µs |
| remover 1 acesso (hash) | 2,69 s | 0,8 µs |

Nas quatro linhas o registro foi gravado na área de extensão (ou removido
logicamente) e o índice foi conferido depois: a B+ achou o id inserido e não
achou o removido, e a hash passou de 3.165 para 3.166 acessos do produto e
voltou a 3.165.

Operações que mudam o endereço de todos os registros (regeneração do arquivo
quando a extensão enche):

| operação | tempo |
|---|---|
| regenerar `produtos.bin` (166.859 registros) | 473,8 ms |
| recriar a B+ depois da regeneração | 8,68 ms |
| inserir 65 acessos (inclui 1 regeneração de `acessos.bin`) | 123,9 s |
| recriar a hash depois da regeneração | 2,72 s |

### 4.5 Compactação de produtos (`.pqno`)

| operação | tempo | detalhe |
|---|---|---|
| compactar | 84,0 ms | 166.859 produtos, 3.444 marcas, 128 categorias |
| descompactar e sobrescrever `produtos.bin` | 43,8 ms | |

Tamanho: 14.016.156 bytes de `produtos.bin` para 1.609.045 bytes de
`produtos.pqno`, ou 11,5%.

Huffman por campo: `id` e `preco` ficam como números, e `marca` e `categoria`
são codificadas com um dicionário Huffman cujo símbolo é o valor inteiro do
campo.

## 5. Análise

**B+ contra índice parcial e pesquisa binária.** A B+ responde em ~0,13 µs
independentemente do id, contra 1,9 a 4,8 µs do índice parcial e ~4,4 a 5,4 µs
da pesquisa binária. A diferença está nos registros lidos do arquivo: a B+ lê
só 1, o índice parcial percorre até 42 registros da cadeia do bloco e a pesquisa
binária lê ~17. Com 2.000 ids aleatórios a B+ leva 0,95 µs, mais que nas cinco
consultas fixas, provavelmente porque ids aleatórios espalham os acessos pela árvore e pelo
arquivo (hipótese, não medida). Mesmo assim fica 3,5× abaixo do
índice parcial e 6× abaixo da pesquisa binária. Para o primeiro produto o
índice parcial (0,11 µs) empata com a B+, porque o registro é a cabeça do
primeiro bloco e ele lê só 1 registro. O índice parcial tem só 3.475 entradas
e a árvore tem altura 3, então com 166 mil produtos a diferença é pequena em
valor absoluto, mas é de uma ordem de grandeza.

**Hash contra busca exaustiva.** A busca exaustiva custa ~0,64 s em qualquer
consulta, porque sempre lê os 2,5 GB. O custo da hash depende de quantos acessos
o produto tem, já que cada acesso é lido do arquivo: de 0,05 µs (produto
inexistente) a 106 ms (139.673 acessos). Para o produto mais acessado o ganho
cai para 6×, porque o tempo passa a ser a leitura dos registros, não a busca
no índice. Para produtos com poucos acessos o ganho passa de quatro ordens de
grandeza.

**Recriar contra modificar o índice.** Recriar a B+ leva ~8,7 ms e a hash
~2,8 s, e o custo cresce com o tamanho do arquivo porque o índice é refeito
lendo todos os registros. Modificar o índice leva menos de 1 µs nos dois casos,
uma diferença de mais de quatro ordens de grandeza na B+ (~20.000×) e de mais
de seis na hash (~4 milhões ×). A
regeneração do arquivo (quando a extensão enche) muda o endereço de todos os
registros e obriga a recriar o índice: no arquivo de acessos ela leva ~2 minutos,
e a recriação da hash mais ~2,7 s.

**Memória.** A B+ ocupa ~8 MB para 166.794 produtos. A hash ocupa ~1,46 GB para
42,4 milhões de acessos, ou ~34 bytes por acesso: um nó de lista de ~24 bytes
por referência (12 bytes de endereço, alinhado, mais o ponteiro) mais o
overhead do alocador, e 21,2 milhões de buckets de 8 bytes.

**Compactação.** O `.pqno` fica com 11,5% do tamanho do `produtos.bin`, porque
`marca` e `categoria` ocupam 62 dos 84 bytes de cada registro e têm só 3.444 e
128 valores distintos. Compactar e descompactar levam 84 ms e 44 ms.

## 6. Limitações

- As medidas são com o cache de página do sistema quente (os arquivos cabem na
  RAM). Uma primeira leitura a frio, direto do disco, seria mais lenta,
  principalmente na busca exaustiva e na pesquisa binária.
- Os tempos de leitura incluem a leitura do registro no arquivo, então também
  dependem do sistema de arquivos e do cache.
- A inserção de um produto cujo id é menor que o da primeira cabeça de bloco
  move a cabeça antiga para a extensão, e nesse caso a B+ é recriada em vez de
  modificada.
- O contador de "maior lista de colisões" da hash só cresce: não diminui nas
  remoções.
- Medidas feitas em um notebook, na bateria, em uma única máquina e em uma
  única rodada completa. Uma rodada anterior, com o perfil de energia em
  economia, deu tempos de 2 a 2,5 vezes maiores e foi descartada.

## 7. Declaração de uso de IA

<!-- REVISAR e ajustar: o texto abaixo descreve o uso registrado nesta sessão; a dupla deve confirmar e completar com o que de fato usou -->

Foi usada a ferramenta de IA Claude Code (Anthropic) como apoio neste trabalho,
nas seguintes tarefas: revisão do código contra o enunciado; migração dos
offsets para 64 bits e do gerador de dados para leitura em blocos; módulo de
cronometragem e métodos de leitura por tipo de índice; compactação Huffman por
campo (`.pqno`); remoção e inserção incrementais na árvore B+ e na hash; e
montagem do programa de benchmark e deste relatório. O código gerado foi
executado e conferido pela dupla. <!-- CONFIRMAR -->
