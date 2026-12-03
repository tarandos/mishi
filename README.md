`mishi` (minishell). Pràctica 2 de Sistemes Operatius Curs 2026.

> Estudiants: Jaume Cladera, Arnau K. Deprez, Matías Volpe

## Progrés

Acabant nivell 6.

## Instalar i compilar

El [Makefile](Makefile) compila tots els nivells per defecte:

```
git clone https://github.com/arnauKL/mishi
cd mishi
make
```

Per compilar només un nivell concret, cal especificar el target:

```
make nivel3
```

Per conveniència, hi ha un target que ens prepara l'entrega (agrupa i comprimeix)

## Canvis i afegits

- Hem afegit una comanda interna `help`, que mostra un petit missatge amb
  versió, nom del shell, grup i any, i mostra una llista amb totes les comandes
  internes disponibles, com a `bash`.

- Els colors es poden desactivar amb la variable d'entorn `NO_COLOR` (motivat
  per la iniciativa [no-color.org](https://no-color.org/)).

- La `prompt` és RGB amb un arc de sant martí. Varia a cada pic.

- `internal_cd` des-tokenitza i té suport per caràcters d'escapada: cometes,
  comes volades i contrabarra (`"`, `'`, `\`). S'ha implementat aquest parsejat
  dins d'aquesta funció a petició de l'enunciat. Les altres funcions no tenen
  suport per aquests caràcters.

- `is_output_redirection` retorna `1` si ho és (es troba un `>`), `0` si no ho
  és i `-1` en cas que hi hagi hagut un error. Permet diferenciar entre error i
  que realment no hi ha redirecció.
