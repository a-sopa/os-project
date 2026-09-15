## Mini-exercício

**Registo de treinos/eventos**

Pretende-se implementar um programa para guardar e processar informação num ficheiro binário.

Considere os registos como correspondentes a eventos produzidos por um dispositivo de monitorização de atividade física (*fitness tracker*) ou similar.

Ao longo deste exercício, o formato de cada registo será construído progressivamente. 

Em todas as alíneas devem ser utilizadas as operações POSIX `open`, `read`, `write` e `close` para acesso aos ficheiros.

Sempre que for necessário transferir vários *bytes*, não deve assumir que uma única chamada a `read` ou `write` transfere necessariamente todos os *bytes* pedidos.
Sugere-se a criação de funções auxiliares para as leituras e as escritas.


### 1. Registos contendo apenas texto

Comece pelo formato mais simples. Cada registo contém apenas um campo de texto com exatamente **64 bytes**:

```text
+------------------------------+
|          64 bytes            |
+------------------------------+
|          64 bytes            |
+------------------------------+
|          64 bytes            |
+------------------------------+
              ...
```

O campo é representado em memória por:

```c
char texto[64];
```

É boa prática definir uma constante no código para guardar o valor literal do tamanho do vetor.

Um texto poderá ter no máximo 63 *bytes* de texto. 
Os *bytes* não utilizados devem ter o valor zero, garantindo assim que o texto fica terminado por `'\0'`.

**a)** Escrever textos

Implemente o programa `write_texts.c`, que cria o ficheiro `texts.bin` e nele escreve, pelo menos, **três registos** contendo textos diferentes.

Por exemplo:

```text
sensor movimento operacional
treino iniciado
treino terminado
```

Calcule o tamanho que este ficheiro deverá ter.

Depois de executar o programa, confirme a dimensão de `texts.bin`.

**b)** Ler textos

Implemente `read_texts.c`, que abre `texts.bin` e apresenta sequencialmente todos os textos nele guardados.

A leitura deve terminar quando for encontrado o fim normal do ficheiro.

Tenha em conta os seguintes pontos:

- Como sabe o programa onde começa o registo seguinte?
- Por que razão deve ler 64 bytes mesmo quando o texto contém menos caracteres?
- O que significa uma chamada a `read` devolver `0`?

### 2. Acrescentar um campo inteiro

Pretende-se agora associar um número inteiro a cada texto.
Este valor representa uma **marca temporal** correspondente ao número de segundos decorridos desde o primeiro registo.

O novo formato de cada registo passa a ser:

```text
+-------------+------------------------------+
|     int     |          64 bytes            |
+-------------+------------------------------+
|     int     |          64 bytes            |
+-------------+------------------------------+
                       ...
```

Cada registo contém, por esta ordem:

```text
int
char[64]
```

**a)** Escrever valores e textos

Crie um novo programa, baseado no anterior, chamado `write_values.c`.

O programa deverá criar `values.bin` e escrever pelo menos três registos.
Calcule a dimensão esperada do ficheiro e tome nota.

Cada campo deverá ser escrito separadamente.
Utilize valores inteiros crescentes.

Confirme novamente a dimensão do ficheiro.
Está de acordo com o cálculo?

**b)** Ler valores e textos

Implemente também `read_values.c`, que lê todos os registos de `values.bin`.

Para cada registo, apresente:

```text
<valor> | <texto>
```

Atente aos seguintes pontos:

- Depois de ler o texto, como sabe onde começa o `int` do registo seguinte?
- Por que razão não seria correto procurar `'\0'` para determinar onde começa o próximo registo?

**c)** Verificar a leitura e a escrita

Execute primeiro:

```console
./write_values
```

e depois:

```console
./read_values
```

Confirme que os valores apresentados correspondem aos valores originalmente escritos.

----

O resto do enunciado será entregue no início da aula e estenderá a solução desenvolvida até este ponto.
