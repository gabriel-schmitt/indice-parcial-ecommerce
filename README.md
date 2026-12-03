# Índices parciais — e-commerce

Trabalho 1 de Estrutura de Dados II: dois arquivos binários de registros de
tamanho fixo, ordenados pela chave, cada um com um índice esparso
(organização sequencial-indexada) e uma área de extensão encadeada para as
inserções.

## Compilar e rodar

```
make
./ecommerce
```

Os arquivos de dados e de índice já estão no repositório. Para gerá-los de
novo a partir do CSV (inserção dos dados iniciais):

```
uv run --with pandas python3 scripts/gerar_dados.py
```

ou, com o pandas instalado, `python3 scripts/gerar_dados.py`. O programa C
recria os `.idx` e os `.ovf` ao abrir.

## Dados

Recorte dos primeiros 200 mil eventos (`dados/2019-Oct-200k.csv`, de
01/10/2019) do dataset
[eCommerce behavior data from multi category store](https://www.kaggle.com/datasets/mkechinov/ecommerce-behavior-data-from-multi-category-store)
(Kaggle). Cada linha do CSV é um evento: um usuário viu um produto, pôs no
carrinho ou comprou.

## Consultas

1. Qual a marca mais vendida?
2. Qual a taxa de conversão de um produto (visualizações, carrinho, compras)?
3. Qual o faturamento por categoria?

As três leem `acessos.bin` um registro por vez e buscam o produto de cada
acesso pelo índice de `produtos`. Nenhum arquivo de dados é carregado inteiro
na memória: só os índices ficam em RAM.

## Arquivos de dados

Registros de tamanho fixo, sem padding (conferido por `_Static_assert`). Os
textos são completados com espaços, sem `'\0'`, e cada registro termina em
`'\n'`. Os números são `int` binários; um deles pode conter o byte `0x0A`,
então um editor de texto às vezes quebra a linha no meio de um registro.

### `produtos.bin` — 30.223 registros de 80 bytes

| bytes | campo | |
|---|---|---|
| 0–3 | `id` | `product_id`, **chave** (sem repetição) |
| 4–7 | `preco` | último preço visto, em centavos |
| 8–15 | `elo` | área + offset do próximo registro da cadeia |
| 16 | `ativo` | `'1'` ativo, `'0'` removido |
| 17–36 | `marca` | última marca não vazia vista (repete) |
| 37–78 | `categoria` | `category_code` (repete) |
| 79 | `fim` | `'\n'` |

Um produto aparece em vários eventos do CSV; o gerador agrupa por
`product_id` e ordena pela chave.

### `acessos.bin` — 200.000 registros de 56 bytes

| bytes | campo | |
|---|---|---|
| 0–3 | `id` | **chave** sequencial, gerada na ordem do CSV |
| 4–7 | `produto` | `product_id` (repete) |
| 8–11 | `usuario` | `user_id` (repete) |
| 12–15 | `preco` | preço no momento do evento, em centavos |
| 16–23 | `elo` | área + offset do próximo registro da cadeia |
| 24 | `ativo` | `'1'` ativo, `'0'` removido |
| 25–35 | `tipo` | `view`, `cart` ou `purchase` (repete) |
| 36–54 | `hora` | `aaaa-mm-dd hh:mm:ss` |
| 55 | `fim` | `'\n'` |

O CSV não tem chave única por evento, então o `id` é um número sequencial.
O preço fica no acesso porque o preço de um produto muda ao longo do dia, e o
faturamento usa o preço de cada compra.

## Arquivos de índice e de extensão

O arquivo principal é dividido em blocos de tamanho fixo. Cada bloco é uma
cadeia ligada pelo campo `elo`, e o índice tem uma entrada por bloco, com o
`id` e o offset da cabeça.

| | registros por bloco | entradas no índice |
|---|---|---|
| produtos | 51 (51 × 80 = 4.080 bytes) | 593 |
| acessos | 73 (73 × 56 = 4.088 bytes) | 2.740 |

O tamanho do bloco faz cada bloco caber numa página de 4 KB. Há um nível de
índice: com 593 e 2.740 entradas de 8 bytes, o índice inteiro cabe em RAM.

Formato do `.idx`: três `int` (registros por bloco, total de registros do
principal, número de entradas) seguidos das entradas `{int id; int offset}`.
O índice é gravado ao sair e ao regenerar, e carregado ao abrir. Se não bater
com o arquivo de dados, é recriado.

`produtos.ovf` e `acessos.ovf` são as áreas de extensão: até 64 registros no
mesmo formato do principal, sem ordem física.

## Operações

- **Consulta pelo índice:** pesquisa binária no índice para achar o bloco e,
  depois, `seek` no arquivo de dados, seguindo a cadeia até o `id`.
- **Pesquisa binária direto no arquivo:** feita sobre o arquivo principal,
  que continua ordenado por posição. A extensão é lida em sequência no fim.
- **Inserção:** o registro vai para a extensão e é ligado na cadeia, depois
  do seu predecessor. Em produtos, um `id` menor que a primeira cabeça ocupa
  a posição dela, e a cabeça antiga vai para a extensão. Em acessos, o `id`
  novo é sempre o maior + 1, então entra no fim da cadeia do último bloco.
- **Remoção:** lógica (`ativo = '0'`). O registro e o elo continuam onde
  estavam, e o `id` fica reservado até a regeneração.
- **Regeneração:** quando a extensão enche, ou pelo menu. Percorre as
  cadeias em ordem, descarta os removidos, reescreve o principal, refaz os
  elos e reconstrói o índice.

| | produtos | acessos |
|---|---|---|
| listar faixa do principal | 1 | 10 |
| listar área de extensão | 2 | 11 |
| consulta pelo índice | 3 | 12 |
| pesquisa binária no arquivo | 9 | 13 |
| imprimir índice | 4 | 14 |
| imprimir cadeia de um bloco | 5 | 15 |
| inserir | 6 | 16 |
| remover | 7 | 17 |
| regenerar | 8 | 18 |

As opções 19, 20 e 21 são as consultas. As opções 22, 23 e 24 são do
Trabalho 2 (índices em memória, abaixo), e a 25 é a compressão de um CSV
do dataset (abaixo).

## Resultados

```
produtos.bin: 30223 produtos de 80 bytes, 0/64 na extensao
produtos.idx: 593 entradas, uma a cada 51 registros
acessos.bin: 200000 acessos de 56 bytes, 0/64 na extensao
acessos.idx: 2740 entradas, uma a cada 73 registros
```

Marca mais vendida (opção 19):

```
  3639 compras, 301 sem marca, 329 marcas

   1  samsung                 857 compras
   2  apple                   659 compras
   3  xiaomi                  299 compras
```

Taxa de conversão do produto 1004767 (opção 20):

```
   P526   1004767  1     254.76  samsung               electronics.smartphone                      -> P527
  view 1595  cart 154  purchase 127
  conversao (compras / visualizacoes): 8.0%
```

Faturamento por categoria (opção 21):

```
  3639 compras, 836 sem categoria, 88 categorias

   1  electronics.smartphone                          750087.55   1665 compras
   2  computers.notebook                               52420.21     97 compras
   3  electronics.video.tv                             28758.76     76 compras

  total das categorias: 990080.34
```

## Trabalho 2: índices em memória

Os dois índices são criados ao abrir o programa e ficam em RAM enquanto ele
roda. Eles não são gravados em disco. A árvore e a hash são em C++
(`src/bptree.hpp`, `src/arvore_produtos.cpp`, `src/hash_acessos.cpp`), com
interface em C para o `main.c`. Por isso o `make` precisa do `g++`.

| opção | |
|---|---|
| 22 | compara o índice parcial com a árvore B+ (até 5 ids de produto) |
| 23 | compara a hash com a busca exaustiva (até 5 ids de produto, em acessos) |
| 24 | recria a árvore e a hash e mostra os tempos |

### Árvore B+ sobre `produtos.id`

- **Árvore B+**: as chaves com o endereço do registro (`Referencia`: área +
  offset em bytes) ficam só nas folhas, ligadas em lista. Os nós internos
  guardam só separadores e ponteiros para os filhos.
- **Ordem 100, até 199 chaves por nó.** A ordem sai do tamanho da página
  (4.096 bytes): cada nó reserva espaço para `2·ordem + 1` entradas de
  12 bytes (`id` + `Referencia`) e `2·ordem + 2` ponteiros de 8 bytes, além
  de 48 bytes de cabeçalho. A maior ordem que cabe em 4 KB é 100
  (48 + 201·12 + 202·8 = 4.076 bytes). O nó divide ao chegar a 200 chaves,
  então fica com no máximo 199.
- Com 30.223 produtos, a altura é 3 (raiz, um nível interno e as folhas).
- A busca dentro do nó, tanto interno quanto folha, é binária.
- Só entram os produtos ativos, do arquivo principal e da extensão.

### Hash sobre `acessos.produto`

- Chave: `product_id` do acesso, que não é a chave de ordenação e se repete
  (um produto tem vários acessos).
- **Tamanho:** o primeiro primo acima de registros / 2, ou seja, fator de
  carga perto de 2. Com 200.000 acessos são 100.003 posições.
- **Função:** mistura de bits do inteiro (xor-shift com multiplicação), depois
  `mod` pelo número de posições.
- **Colisões por encadeamento separado:** cada posição aponta para uma lista
  de chaves distintas, e cada chave tem a sua lista de endereços de acessos.
  Repetição do mesmo produto não conta como colisão.
- Resultado: 30.223 produtos distintos nas 100.003 posições, 4.145 colisões,
  maior lista com 5 chaves.

### Tempos

Medidos num Windows 11 com gcc/g++ 16.2 (`-O2`), sobre os arquivos do
repositório. O sistema já tinha os arquivos em cache, então quase não há
leitura de disco de verdade. Cada consulta do índice é repetida 100 vezes e
a busca exaustiva 3 vezes, e a tabela mostra a média. Nos dois lados da
comparação o registro encontrado é lido do arquivo.

**Criação dos índices em memória**

| índice | registros | tempo |
|---|---|---|
| árvore B+ (produtos) | 30.223 | 3,1 ms |
| hash (acessos) | 200.000 | 23,2 ms |

**Consultas pela chave: índice parcial (arquivo) × árvore B+**

| produto | índice parcial | registros lidos | árvore B+ | comparações |
|---|---|---|---|---|
| 1001588 (primeiro) | 3,96 µs | 1 | 2,66 µs | 17 |
| 1004767 | 41,73 µs | 17 | 2,24 µs | 17 |
| 13100041 | 15,50 µs | 7 | 2,17 µs | 17 |
| 1307067 | 34,58 µs | 16 | 2,18 µs | 16 |
| 100000000 (não existe) | 70,76 µs | 31 | 0,03 µs | 13 |

O índice parcial acha o bloco com 9 ou 10 comparações, mas depois percorre a
cadeia lendo até 51 registros do arquivo. A árvore chega direto ao endereço
e lê só um registro, ou nenhum quando o id não existe.

**Consultas por coluna que não é chave: busca exaustiva × hash**

| produto | acessos | busca exaustiva | hash |
|---|---|---|---|
| 1004767 | 1.876 | 10.990,8 µs | 5.743,8 µs |
| 1005115 | 2.039 | 9.146,3 µs | 5.705,7 µs |
| 1001588 | 17 | 9.797,1 µs | 60,7 µs |
| 13100041 | 1 | 9.407,1 µs | 2,3 µs |
| 999 (não existe) | 0 | 9.842,2 µs | 0,01 µs |

A busca exaustiva sempre lê os 200.000 registros. A hash acha a lista com
1 comparação e lê só os acessos do produto. Nos produtos mais vistos, ler
cerca de 2 mil registros fora de ordem (um `fseek` por registro) custa mais
da metade da busca exaustiva, que lê o arquivo em sequência.

**Inclusão e remoção com recriação dos índices**

Depois de cada inclusão ou remoção que dá certo, o índice do arquivo
alterado é recriado inteiro a partir dos arquivos de dados (opções 6, 7 e 8
para produtos, 16, 17 e 18 para acessos).

| operação | índice recriado | registros no índice | tempo |
|---|---|---|---|
| inserir produto 5 (vira cabeça do 1º bloco) | árvore B+ | 30.224 | 3,06 ms |
| inserir produto 13100042 (vai para a extensão) | árvore B+ | 30.225 | 3,11 ms |
| remover produto 1004767 | árvore B+ | 30.224 | 2,72 ms |
| regenerar produtos | árvore B+ | 30.224 | 4,18 ms |
| inserir acesso 200001 | hash | 200.001 | 22,52 ms |
| remover acesso 5 | hash | 200.000 | 23,87 ms |
| regenerar acessos | hash | 200.000 | 22,66 ms |

Recriar é simples e rápido o bastante para estes tamanhos. Também seria
preciso recriar quando a regeneração muda a posição de todos os registros,
porque os endereços guardados nos índices deixam de valer.

## Compressão: Huffman nas colunas `brand` e `category_code`

A opção 25 pede o caminho de um CSV do dataset (um mês inteiro baixado do
Kaggle, por exemplo; em branco, usa o recorte `dados/2019-Oct-200k.csv`) e
comprime as colunas `brand` e `category_code` com Huffman (`src/compressao.c`). O
resultado vai para um arquivo com o mesmo nome e a extensão `.inho`, na
pasta do CSV. As outras colunas não entram.

- **Símbolo = valor inteiro da coluna.** As duas colunas têm poucos valores
  distintos, que se repetem muito, então cada valor distinto (inclusive o
  vazio) é um símbolo, com uma árvore de Huffman por coluna. Cada linha do
  CSV vira só os dois códigos.
- **Árvore:** junta sempre os dois nós de menor frequência; no empate, o de
  menor índice. A descompressão monta a mesma árvore a partir do dicionário
  gravado no arquivo.
- **Memória:** o CSV é lido linha a linha, duas vezes (frequências e depois
  códigos). Só os dicionários de valores ficam em RAM.
- **Conferência:** depois de comprimir, o programa decodifica o `.inho` e
  compara cada valor com o CSV.

Formato do `.inho`:

| parte | conteúdo |
|---|---|
| cabeçalho | `"INH1"` e a quantidade de registros (`int`) |
| dicionário de `brand` | quantidade de valores; para cada um: tamanho (`int`), texto e frequência (`int`) |
| dicionário de `category_code` | igual |
| códigos | `brand` e `category_code` de cada linha, bit a bit, sem separador |

### Resultados da compressão

Medidos no Linux com gcc 11.4 (`-O2`). A redução é calculada sobre o texto das
duas colunas no CSV, sem as vírgulas; a última linha compara com os campos de
tamanho fixo do `produtos.bin` (20 + 42 bytes).

| | recorte do repo | outubro inteiro |
|---|---|---|
| CSV | `2019-Oct-200k.csv`, 26,7 MB | `2019-Oct.csv`, 5,67 GB |
| registros | 200.000 | 42.448.764 |
| valores distintos (brand / category_code) | 1.748 / 124 | 3.446 / 127 |
| bits por registro, em média (brand / category_code) | 6,54 / 3,92 | 6,54 / 3,90 |
| texto das duas colunas no CSV | 4.095.064 bytes | 865.706.442 bytes |
| `.inho` (dicionários + códigos) | 290.201 bytes | 55.422.891 bytes |
| redução sobre o texto das colunas | 92,9% (14,1×) | 93,6% (15,6×) |
| redução sobre os campos de tamanho fixo | 97,7% | 97,9% |
| tempo de compressão | 0,10 s | 18,7 s |
| tempo de decodificação | 0,02 s | 2,2 s |
| conferência | 200.000 iguais | 42.448.764 iguais |

O valor mais frequente nas duas colunas é o vazio (14% das linhas sem
`brand` e 32% sem `category_code` no mês inteiro), que fica com o código
mais curto: 3 bits em `brand` e 2 bits em `category_code`.

## Uso de IA

Usamos o Claude Opus 5.5, da Anthropic, como apoio ao longo do trabalho, principalmente em:

- discussão do formato dos registros e do índice;
- escrita e revisão de funções em C;
- testes das buscas, da inserção, da remoção e das consultas;
- no Trabalho 2, revisão e correções do código da árvore B+ e da hash, medição dos tempos e testes da recriação dos índices.

As decisões de estrutura e de funcionamento foram nossas; a IA funcionou como
par de programação.
