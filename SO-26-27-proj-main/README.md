# cloudIST

This repository contains implementation for the cloudIST operating systems project. 
The program simulates a data center that manages servers, VM types, reservations, and VM execution commands.

## Project Structure

### Core source files

- `main.c`: Program entry point, command loop, and command-line configuration.
- `parser.c` / `parser.h`: Parsing of command-line values and commands read from
  standard input.
- `datacenter.c` / `datacenter.h`: Data center configuration, VM type
  registration, reservations, execution, listing, and waits.
- `datacenter_utils.c` / `datacenter_utils.h`: VM type and reservation lookup,
  reservation validation and allocation, cleanup, and VM lifecycle helpers.
- `resources.c` / `resources.h`: Resource operations for CPU, RAM, and disk.
- `filesystem.c` / `filesystem.h`: Filesystem checks and absolute-path
  resolution.
- `constants.h`: Limits used by the data center, reservations, VM types, and
  identifiers.


#### Notas de Projeto

Basicamente o que temos de fazer é:
- Ordenar os ficheiros .conf;
- Usar um for (exterior) para iterar sobre os varios ficheiros conf, utilizando fd = open(...);
- Dentro de cada ficheiro fazer um while/for até chegar ao EOF, em que executa cada linha de texto por ordem;
- Para escolher esse comando temos de fazer um switch case (que está basicamente implementado) temos só de adaptar provavelmente