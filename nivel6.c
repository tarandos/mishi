/*
 * Desembre 2026
 *
 * Minishell Sistemes Operatius, nivell 6.
 *
 * Grup 101, subgrup "cé menos menos":
 * 		- Jaume Cladera
 * 		- Arnau K. Deprez
 * 		- Matías Volpe
 */

#ifndef _POSIX_C_SOURCE
#define _POSIX_C_SOURCE 200112L
#endif

#include <errno.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>
#include <fcntl.h> /* open() */
#include <sys/stat.h> /* annex 3 nivell6: S_IRUSR | S_IWUSR */

/* =-------------------= configuracions =-------------------= */

#define MISHI_OK 0
#define MISHI_ERR -1
#define MISHI_EOF 2

#define MAX_PATH_LEN 128
#define COMMAND_LINE_SIZE 1024
#define ARGS_SIZE 64
#define N_JOBS 64
#define TOKEN_DELIMITER " \t\r\n"

/* colors */
#define RESET "\x1b[0m"
#define BOLD "\x1b[1m"
#define DIM "\x1b[2m"
#define ITALIC "\x1b[3m"
#define UNDERLINE "\x1b[4m"

#define BLACK "\x1b[30m"
#define RED "\x1b[31m"
#define GREEN "\x1b[32m"
#define YELLOW "\x1b[33m"
#define BLUE "\x1b[34m"
#define MAGENTA "\x1b[35m"
#define CYAN "\x1b[36m"
#define WHITE "\x1b[37m"
#define GRAY "\x1B[38;2;176;174;174m"

#define B_BLACK "\x1b[90m"
#define B_RED "\x1b[91m"
#define B_GREEN "\x1b[92m"
#define B_YELLOW "\x1b[93m"
#define B_BLUE "\x1b[94m"
#define B_MAGENTA "\x1b[95m"
#define B_CYAN "\x1b[96m"
#define B_WHITE "\x1b[97m"

/* colors del arc de sant martí */
const char *rainbow[] = {RED, B_YELLOW, GREEN, CYAN, BLUE, MAGENTA};

int use_color = 1;
int hue_offset = 15;

/* =-------------------= macros =-------------------= */

/* https://stackoverflow.com/a/1941336 */
#define DEBUG
#ifdef DEBUG
#define DEBUG_PRINT(...) do { \
    fprintf(stderr, GRAY); \
    fprintf(stderr, __VA_ARGS__); \
    fprintf(stderr, RESET); } while (0)
#else
#define DEBUG_PRINT(...) do { } while (0)
#endif

#define ARRAY_LEN(arr) (sizeof(arr) / sizeof(arr[0]))

/* =-------------------= nous tipus =-------------------= */

/*
 * tipus `builtin_fn` tipus punter a funció:
 * retorna `int` i reb `char **`
 */
typedef int (*builtin_fn)(char **);

/*
 * struct per guardar builtins amb el nom p. ex. "cd" i la funció
 * interna p. ex "internal_cd"
 */
struct builtin {
    char *name;
    builtin_fn func;
};

/*
 * struct per guardar informació del job
 */
struct info_job {
    pid_t pid;
    char estat;                  /* guarda char d'estat (veure enum estat_job a continuació) */
    char cmd[COMMAND_LINE_SIZE]; /* línea de comanda associada */
};

/*
 * Enum amb tots els possibles estats pel struct info_job:
 * 'N': Ningun, 'E': Executant-se, 'D': Detingut, 'F': Finalitzat
 *
 * Permet fer
 * jobs_list[0].estat = FINALITZAT;
 * Enlloc de
 * jobs_list[0].estat = 'F';
 */
enum estat_job {
    NINGUN = 'N',
    EXECUTANT = 'E',
    DETINGUT = 'D',
    FINALITZAT = 'F',
};

/* =-------------------= prototips =-------------------= */
int execute_line(char *line);
int is_output_redirection(char **args);
int launch_external(char **args, int is_bg);
int print_prompt(void);
char *read_line(char *line);
int parse_args(char *line, char **args);
void strip_newline(char *line);

/* jobs list */
int is_background(char **args);
int jobs_list_add(pid_t pid, char estado, char *cmd);
int jobs_list_find(pid_t pid);
int jobs_list_remove(int pos);

/* builtins */
int internal_bg(char **args);
int internal_cd(char **args);
int internal_exit(char **args);
int internal_export(char **args);
int internal_fg(char **args);
int internal_help(char **args); // no feia falta ficar-la però era fàcil d afegir
int internal_jobs(char **args);
int internal_source(char **args);

/* signal handling */
void ctrlc(int signum);
void ctrlz(int signum);
void reaper(int signum);

/* colors */
void hue_to_rgb(int h, int *r, int *g, int *b);
size_t visible_len(const char *s);
void print_gradient(const char *s, size_t *idx, size_t total, int bold);
void print_rainbow(const char *s, size_t *idx, int bold);

/* =-------------------= globals =-------------------= */

/* array que guarda tots els builtins disponibles (nom i punter a la funció) */
struct builtin builtins[] = {
    {"bg", internal_bg},         {"cd", internal_cd},   {"exit", internal_exit},
    {"export", internal_export}, {"fg", internal_fg},   {"help", internal_help},
    {"jobs", internal_jobs},     {"source", internal_source},
};

struct info_job jobs_list[N_JOBS];
int n_jobs = 0;

/* nom del programa, es popula amb `argv[0]` a l'inici del programa */
char program_name[COMMAND_LINE_SIZE];

/* guarda una còpia de la línia original escrita per l'usuari */
char orig_line[COMMAND_LINE_SIZE];

/* arreglo xorra per evitar que s imprimeixi el prompt dos pics en fer C-z */
/* a 1 si un handler ha escrit algo i fa falta tornar a mostrar el prompt */
volatile sig_atomic_t need_prompt = 0;

/* =-------------------= implementacions =-------------------= */

/*
 * Conté el bucle principal del shell
 */
int main(int argc, const char **argv) {
    (void)argc;

    char line[COMMAND_LINE_SIZE];
    int status;

    // guardam el nom del minishell
    strncpy(program_name, argv[0], COMMAND_LINE_SIZE);

    // instanciam `jobs_list` i inicialitzam `jobs_list[0]`
    jobs_list[0].pid = 0;
    jobs_list[0].estat = NINGUN;
    memset(jobs_list[0].cmd, '\0',
           sizeof(jobs_list[0].cmd)); // emplena tots els espais de `jobs_list[0].cmd` amb '\0'

    // definim que s'ha de fer quan es reb un senyal
    signal(SIGCHLD, reaper); // SIGCHLD --> senyal de que acaba un procés fill
    signal(SIGINT, ctrlc);   // SIGINT  --> senyal de que es tira ctrl + c
    signal(SIGTSTP, ctrlz);  // SIGTSTP --> senyal control-z

    // x no liarla amb els colors
    char *no_color = getenv("NO_COLOR");
    if ((no_color != NULL && no_color[0] != '\0') || !isatty(STDOUT_FILENO))
        use_color = 0;

    // bucle principal
    while (1) {
        /* emplenam `line` amb input d'usuari */
        char *ptr = read_line(line);

        if (ptr == NULL) {
            if (feof(stdin)) {
                internal_exit(NULL);
            }

            fprintf(stderr, RED "%s: %s\n" RESET, program_name, strerror(errno));
            return MISHI_ERR; // fallo del fgets()
        }

        DEBUG_PRINT("[read_line() -> ptr: %s]\n", ptr != NULL ? ptr : "(null)");
        DEBUG_PRINT("[read_line() -> line: %s]\n", line);

        status = execute_line(line);

        if (status == MISHI_ERR) {
            fprintf(stderr, RED "%s: hi ha hagut un error\n" RESET, program_name);
        }
    }

    return MISHI_OK;
}

/*
 * comprova si es tracta d'un builtin (internal_XXX)
 * i l'executa en cas que sí
 *
 * Retorna 0 (false) si no és un builtin
 */
int check_internal(char **args) {
    for (size_t i = 0; i < ARRAY_LEN(builtins); i++) {

        if (strcmp(args[0], builtins[i].name) == 0) {
            DEBUG_PRINT("[%s()]\n", builtins[i].name);
            if (builtins[i].func(args) != MISHI_OK) {
                // ERROR en el builtin
                DEBUG_PRINT("error en %s\n", builtins[i].name);
            }
            return 1; // sempre q s'hagi trobat que és un buitin, retornar 1
        }
    }

    return 0;
}

/*
 * S'hi passa una línia sencera acabada amb \0.
 * line es destrueix i es divideix en una llista de strings (args)
 * S'executa la llista de strings (args)
 */
int execute_line(char *line) {
    char *args[ARGS_SIZE] = {0};

    strncpy(orig_line, line, COMMAND_LINE_SIZE - 1);
    orig_line[COMMAND_LINE_SIZE - 1] = '\0';

    int n_args = parse_args(line, args);
    if (n_args == 0) {
        return MISHI_OK;
    }

#ifdef DEBUG /* mostrar args */
    fprintf(stderr, GRAY); \
    fprintf(stderr, "[parse_args() -> ");
    for (size_t i = 0; args[i] != NULL; i++) {
        fprintf(stderr, " '%s'", args[i]);
    }
    fprintf(stderr, "]\n");
    fprintf(stderr, RESET);
#endif // DEBUG

    int is_bg = is_background(args);
    if (args[0] == NULL) {
        /* la línia era només un `&` */
        return MISHI_OK;
    }

    /* Nota: check_internal() tb executa, no només checkeja */
    if (!check_internal(args)) {

        /* En cas de no ser una comanda interna, executa */
        launch_external(args, is_bg);
    }

    return MISHI_OK;
}

/*
 * Booleà que troba a partir dels arguments si al final hi tenim un `>`.
 * retorna 1 (cert) si es tracta d'un redireccionament i substituirà l'argument
 * `>` per NULL.
 * retorna 0 (fals) si no hi ha redirecció.
 * retorna -1 si hi ha un error.
 */
int is_output_redirection(char **args) {
    for(size_t i = 0; args[i] != NULL; i++) {
        /* només un nom de fitxer i res més */
        
        /* trobam el `>` */
        if (strcmp(args[i], ">") == 0) {

            /* hem d tenir un filename i res més */
            /* pentura args[i+2] no segfaultea xq només s'hi accedeix quan
             * args[i+1] NO sigui NULL */
            if (args[i + 1] == NULL || args[i + 2] != NULL) {
                fprintf(stderr, RED "%s: syntax: command > file\n" RESET, program_name);
                return 0;
            }

            
            int fd = open(args[i + 1], O_WRONLY | O_CREAT | O_TRUNC, S_IRUSR | S_IWUSR);
            if (fd == -1) {
                fprintf(stderr, RED "%s: %s: %s\n" RESET, program_name, args[i + 1], strerror(errno));
                return 0;
            }
            if (dup2(fd, STDOUT_FILENO) == -1) {
                fprintf(stderr, RED "%s: dup2: %s\n" RESET, program_name, strerror(errno));
                close(fd);
                return 0;
            }
            close(fd);
            
            args[i] = NULL;   /* execvp() no ha d rebre '>' ni el fitxer */
            return 1;
        }
    }

    return 0;
}

/*
 * executa una comanda externa
 */
int launch_external(char **args, int is_bg) {

    pid_t pid;

    pid = fork(); /* a partir d'ara tenim 2 processos */

    if (pid == 0) { /* procés fill */

#ifdef DEBUG
        pid_t ppid = getppid();
        DEBUG_PRINT("\nPID pare:\t%d\n", ppid);
#endif
        /* el pare gestiona C-c i C-z: */
        signal(SIGINT, SIG_IGN);
        signal(SIGTSTP, SIG_IGN);

        if (is_output_redirection(args) == -1) exit(EXIT_FAILURE);

        /* execvp() executa els arguments */
        if (execvp(args[0], args) == -1) {
            if (errno == ENOENT) {
                /* enlloc d 'no such file ...', que digui 'command not found' */
                fprintf(stderr, RED "%s: command not found\n" RESET, args[0]);
            } else {
                fprintf(stderr, RED "%s: %s\n" RESET, args[0], strerror(errno));
            }
            exit(EXIT_FAILURE); /* Si retorna, mata el fill */
        }
    } else if (pid < 0) {
        /* -1 és un error de fork() */
        fprintf(stderr, RED "%s: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;

    } else {
        /* procés pare */

        if (is_bg) {
            jobs_list_add(pid, EXECUTANT, orig_line);
        } else {
            /* actualiza estats de jobs_list[0] */
            jobs_list[0].pid = pid;
            jobs_list[0].estat = EXECUTANT;
            memset(jobs_list[0].cmd, '\0', sizeof(jobs_list[0].cmd));

            /* Copiam cmd a dins la taula */
            strncpy(jobs_list[0].cmd, orig_line, COMMAND_LINE_SIZE);

            DEBUG_PRINT("PID fill: \t%d\n", pid);
            DEBUG_PRINT("Comanda del fill en primer pla (jobs_list[0].cmd): %s\n",
                        jobs_list[0].cmd);

            while (jobs_list[0].pid > 0) {
                pause();
            }
        }
    }

    return MISHI_OK;
}

/*
 * imprimeix el prompt a partir de les variables d'entorn USER i PWD
 */
int print_prompt(void) {
    const char *pwd = getenv("PWD");
    const char *user = getenv("USER");
    const char *home = getenv("HOME");

    if (pwd == NULL)
        pwd = "";
    if (user == NULL)
        user = "";

    /* si PWD està dins de $HOME, el mostram com a ~/... */
    const char *tilde = "";
    const char *path = pwd;
    if (home != NULL && home[0] != '\0') {
        size_t hlen = strlen(home);
        if (strncmp(pwd, home, hlen) == 0 && (pwd[hlen] == '\0' || pwd[hlen] == '/')) {
            tilde = "~";
            path = pwd + hlen;
        }
    }

    // bàsic uns quants colors
    // printf( "[" GREEN "%s" RESET GRAY " :: " RESET BLUE "%s%s" RESET "] " BOLD "$" RESET " ",
    // user, tilde, path); return EXIT_SUCCESS;

    char buf[COMMAND_LINE_SIZE];
    snprintf(buf, sizeof buf, "[%s :: %s%s]", user, tilde, path);

    if (use_color) {
        size_t idx = 0;
        // print_rainbow(buf, &idx, 1);
        // printf(" ");
        // print_rainbow("$", &idx, 1);
        // printf(" ");

        size_t total = visible_len(buf) + 1; /* +1 pel '$' */
        print_gradient(buf, &idx, total, 1);
        printf(" ");
        print_gradient("$", &idx, total, 1);
        printf(" ");
    } else {
        printf("%s $ ", buf);
    }
    return EXIT_SUCCESS;
}

/*
 * imprimeix el prompt i llegeix una línia de stdin
 *
 * retorna un punter a la línia llegida o NULL si hi ha un error o un EOF.
 */
char *read_line(char *line) {

    need_prompt = 0;
    print_prompt();
    fflush(stdout);

    while (fgets(line, COMMAND_LINE_SIZE, stdin) == NULL) {
        if (!feof(stdin) && errno == EINTR) {
            /* interromput per un senyal: no és un error */
            clearerr(stdin);
            if (need_prompt) {
                need_prompt = 0;
                print_prompt();
                fflush(stdout);
            }
            continue; /* tornam a esperar input sense mostrar prompt */
        }
        /* si fgets() retorna NULL hi ha hagut un error o EOF */
        return NULL;
    }

    strip_newline(line);
    return line;
}

/*
 * li passam la línia llegida acabada amb \0 `line`
 * i la llista de strings `args` a ser emplenada
 *
 * `line` es destrueix
 */
int parse_args(char *line, char **args) {

    char *token = strtok(line, TOKEN_DELIMITER);
    int idx = 0;

    while (token != NULL && idx < ARGS_SIZE - 1) {

        if (token[0] == '#') {
            /* Si *comença* amb '#' és un comentari */
            break;
        }

        args[idx++] = token;

        /* strtok() guarda estat, guarda el seg char després del split token, x
         * això li passam NULL */
        token = strtok(NULL, TOKEN_DELIMITER);
    }

    args[idx] = NULL;
    return idx;
}

/*
 * sobreescriu el \n del final de `line` amb un '\0'
 */
void strip_newline(char *line) { line[strcspn(line, "\n")] = '\0'; }

/* ------------------------ builtins ------------------------ */

/* 
 * si la comanda està detinguda (PID `D` comanda) passarà a `EXECUTANT`
 * i en background (`&`).
 * si la comanda està `EXECUTANT` en segon pla, error xq ja està executant-se
 */
int internal_bg(char **args) {
    if (args[1] == NULL || args[2] != NULL) {
        /* args ha de ser només el n_job (índex a dins jobs_list[]) */
        fprintf(stderr, RED "bg: syntax: bg <n job>\n" RESET);
        return MISHI_ERR;
    }

    int pos = atoi(args[1]);
    if (pos < 1 || pos > n_jobs) {
        fprintf(stderr, RED "bg %s: no such job\n" RESET, args[1]);
        return MISHI_ERR;
    }

    if (jobs_list[pos].estat == EXECUTANT) {
        fprintf(stderr, RED "bg %s: job already in background\n" RESET, args[1]);
        return MISHI_ERR;
    }

    /* D -> E i afegir " &" al cmd */
    jobs_list[pos].estat = EXECUTANT;
    size_t len = strlen(jobs_list[pos].cmd);
    if (len + 2 < COMMAND_LINE_SIZE) {
        /* si no hi cap no el posam */
        strcat(jobs_list[pos].cmd, " &");
    }

    /* enviar senyal SIGCONT al PID de jobs_list[pos] */
    if (kill(jobs_list[pos].pid, SIGCONT) == -1) {
        fprintf(stderr, RED "%s: kill: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;
    }
    fprintf(stderr, RED "[internal_bg()-> senyal %d (SIGCONT) enviada a %d (%s)]\n" RESET,
            SIGCONT, jobs_list[pos].pid, jobs_list[pos].cmd);

    /* mismo formato que al lanzar un comando en 2º plano */
    printf("[%d] %d\t%c\t%s\n", pos, jobs_list[pos].pid,
           jobs_list[pos].estat, jobs_list[pos].cmd);
    fflush(stdout);
    return MISHI_OK;
}

/*
 * reb llista de strings amb els arguments de cd i canvia el directori
 */
int internal_cd(char **args) {
    const char *target;
    char path[COMMAND_LINE_SIZE]; /* destí quan s hagi parsejat */

    if (args[1] == NULL) {
        /* cas que ens passen `cd` tot sol -> anar a $HOME */
        target = getenv("HOME");
        if (target == NULL) {
            fprintf(stderr, RED "%s: cd: HOME is not set\n" RESET, program_name);
            return MISHI_ERR;
        }
    } else {
        /* tornam a ajuntar args amb espais xq strtok s ha carregat el
         * path x dins comes i backslashes */
        char joined[COMMAND_LINE_SIZE];
        size_t len = 0;

        for (int i = 1; args[i] != NULL; i++) {
            size_t n = strlen(args[i]);
            if (len + n + 2 > sizeof joined) {
                fprintf(stderr, RED "%s: cd: path too long\n" RESET, program_name);
                return MISHI_ERR;
            }
            if (i > 1)
                joined[len++] = ' ';
            memcpy(joined + len, args[i], n);
            len += n;
        }
        joined[len] = '\0';

        /* ara recorrem joined x veure si hi ha quotes o no */
        size_t p = 0;    /* posició d'escriptura dins `path` */
        int n_words = 0; /* paraules separades per espais sense escapar */
        int in_word = 0;
        char quote = '\0'; /* '\0' = fora de comes; '"' o '\'' = dins */

        for (size_t i = 0; joined[i] != '\0'; i++) {
            char c = joined[i];

            if (quote == '\'') {
                /* dins '...': tot literal fins la propera ' */
                if (c == '\'')
                    quote = '\0';
                else
                    path[p++] = c;

            } else if (quote == '"') {
                /* dins "...": només s'escapen \" i \\ */
                if (c == '"')
                    quote = '\0';
                else if (c == '\\' && (joined[i + 1] == '"' || joined[i + 1] == '\\'))
                    path[p++] = joined[++i];
                else
                    path[p++] = c;

            } else if (c == ' ') {
                /* espai sense escapar: final de paraula */
                in_word = 0;

            } else {
                if (!in_word) {
                    in_word = 1;
                    if (++n_words > 1)
                        break; /* massa arguments */
                }

                if (c == '"' || c == '\'')
                    quote = c;
                else if (c == '\\')
                    /* `\x` -> x. Si és el darrer caràcter, és un `\ ` final
                     * (strtok s'ha menjat l'espai): afegim l'espai. */
                    path[p++] = (joined[i + 1] != '\0') ? joined[++i] : ' ';
                else
                    path[p++] = c;
            }
        }

        if (n_words > 1) {
            fprintf(stderr, RED "%s: cd: too many arguments\n" RESET, program_name);
            return MISHI_ERR;
        }
        if (quote != '\0') {
            fprintf(stderr, RED "%s: cd: unterminated quote (%c)\n" RESET, program_name, quote);
            return MISHI_ERR;
        }
        path[p] = '\0';

        if (strcmp(path, "-") == 0) {
            /* cas que ens passen `cd -` -> anar a $OLDPWD */
            target = getenv("OLDPWD");
            if (target == NULL) {
                fprintf(stderr, RED "%s: cd: OLDPWD is not set\n" RESET, program_name);
                return MISHI_ERR;
            }
        } else {
            /* tots els altres casos: `cd ex_dir` */
            target = path;
        }
    }

    if (chdir(target) != 0) {
        fprintf(stderr, RED "%s: cd: %s: %s\n" RESET, program_name, target, strerror(errno));
        return MISHI_ERR;
    }

    /* Actualitzar PWD i OLDPWD. */
    char buf[MAX_PATH_LEN * 2]; // 128 m ha parescut poc
    if (getcwd(buf, sizeof buf) == NULL) {
        fprintf(stderr, RED "%s: cd: getcwd: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;
    }

    const char *old_pwd = getenv("PWD");
    if (old_pwd != NULL && setenv("OLDPWD", old_pwd, 1) != 0) {
        fprintf(stderr, RED "%s: cd: setenv: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;
    }

    if (setenv("PWD", buf, 1) != 0) {
        fprintf(stderr, RED "%s: cd: setenv: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;
    }

    return MISHI_OK;
}

/*
 * atura execució
 */
int internal_exit(char **args) {
    (void)args;
    printf("adéu!\n");
    exit(0);
}

/*
 * defineix el valor d'una variable d'entorn
 */
int internal_export(char **args) {
    if (args[1] == NULL) {
        fprintf(stderr, RED "%s: export: falten arguments\n" RESET, program_name);
        return MISHI_ERR;
    }

    /* dins args[1] tenim 'KEY=VALUE' */
    char *key_ptr = strtok(args[1], "=");
    char *value_ptr = strtok(NULL, "=");

    if (value_ptr == NULL) {
        /* no s'ha trobat el '=' */
        fprintf(stderr, RED "%s: export: expected 'KEY=VALUE' argument syntax\n" RESET, program_name);
        return MISHI_ERR;
    }

    DEBUG_PRINT("args[1]: %s\n", args[1]);
    DEBUG_PRINT("key_ptr: %s\n", key_ptr);
    DEBUG_PRINT("value_ptr: %s\n", value_ptr);

    if (setenv(key_ptr, value_ptr, 1) == -1) {
        fprintf(stderr, RED "%s: export: %s\n" RESET, program_name, strerror(errno));
        return MISHI_ERR;
    }

    printf("$%s is now '%s'\n", key_ptr, getenv(key_ptr));
    return MISHI_OK;
}

/* 
 * passa el procés a fg i passa de detingut a executant-se
 */
int internal_fg(char **args) {
    if (args[1] == NULL || args[2] != NULL) {
        /* només exactamente un argument */
        fprintf(stderr, RED "fg: syntax: fg <n job>\n" RESET);
        return MISHI_ERR;
    }

    /* existeix? (atoi("abc") = 0 tb cau aquí) */
    int pos = atoi(args[1]);
    if (pos < 1 || pos > n_jobs) {
        fprintf(stderr, RED "fg %s: no such job\n" RESET, args[1]);
        return MISHI_ERR;
    }

    /* si estava detingut, SIGCONT */
    /* si enviam SIGCONT aquí abans d moure a jobs_list[0] és possible que el
     * procés acabi en aquell instant, el reaper el tracti com a background i
     * `fg` es quedarà al pause() per sempre. */
    if (jobs_list[pos].estat == DETINGUT) {
        if (kill(jobs_list[pos].pid, SIGCONT) == -1) {
            fprintf(stderr, RED "%s: kill: %s\n" RESET, program_name, strerror(errno));
            return MISHI_ERR;
        }
        fprintf(stderr, "[internal_fg()-> Senyal %d (SIGCONT) enviada a %d (%s)]\n",
                SIGCONT, jobs_list[pos].pid, jobs_list[pos].cmd);
    }

    /* copiar a jobs_list[0] sense ' &' final i amb estat 'E' */
    jobs_list[0] = jobs_list[pos];
    jobs_list[0].estat = EXECUTANT;
    char *amp = strstr(jobs_list[0].cmd, " &");
    if (amp != NULL) {
        *amp = '\0';
    }

    jobs_list_remove(pos);

    /* mostrar cmd sense & */
    printf("%s\n", jobs_list[0].cmd);
    fflush(stdout);

    /* esperar mentre segueixi en foreground */
    while (jobs_list[0].pid > 0) {
        pause();
    }
    return MISHI_OK;
}

/*
 * Imprimeix els builtins que tenim
 */
int internal_help(char **args) {
    (void)args;

    printf("mishi, versió 0.1. ");
    printf("Minishell Sistemes Operatius (Desembre 2026)\n");
    printf("Grup 101, subgrup 'cé menos menos'\n");
    printf("Jaume Cladera, Arnau K. Deprez i Matías Volpe.\n");
#ifdef DEBUG
    printf("compilat amb DEBUG (mostra molts missatges)\n");
#endif
    printf("Built-in commands: \n");
    printf("------------------ \n");
    for (size_t i = 0; i < ARRAY_LEN(builtins); i++) {
        printf("%s ", builtins[i].name);
    }
    printf("\n");
    return MISHI_OK;
}

/*
 * mostra els processos aturats o en background
 * format igual que el de bash
 */
int internal_jobs(char **args) {
    (void)args;
    for (int i = 1; i <= n_jobs; i++) {
        fprintf(stdout, "[%d] %d\t%c\t%s\n", i, jobs_list[i].pid, jobs_list[i].estat,
                jobs_list[i].cmd);
    }
    return MISHI_OK;
}

/* executa línies de fitxers */
int internal_source(char **args) {
    /* comprovam la línia */
    if ((args[1] == NULL) || (args[2] != NULL)) {
        fprintf(stderr, RED "SYNTAX ERROR\n source: source [FILE]\n" RESET);
        return MISHI_ERR;
    }

    /* si hem arribat aquí vol dir que tenim source amb més d'un argument */
    FILE *file = fopen(args[1], "r");
    if (file == NULL) {
        fprintf(stderr, RED "%s: source: %s: %s\n" RESET, program_name, args[1], strerror(errno));
        return MISHI_ERR;
    }
    char line[COMMAND_LINE_SIZE];

    while (fgets(line, COMMAND_LINE_SIZE, file) != NULL) {
        size_t length = strlen(line);
        /* Miram per si length es només un salt de línia */
        if (length > 0 && line[length - 1] == '\n') {
            line[length - 1] = '\0';
        }

        fflush(file);

        if (strlen(line) > 0) {
            execute_line(line);
        }
    }
    fclose(file);
    return MISHI_OK;
}

/* ------------------- signal handling ------------------- */

/*
 * handler per SIGINT (C-c):
 * mata el fill en fg
 */
void ctrlc(int signum) {
    (void)signum;          // signum = SIGINT és l'únic cas possible
    signal(SIGINT, ctrlc); // x si es desassigna

    /* fer q hi hagi un salt de línia en fer un C-c */
    write(STDOUT_FILENO, "\n", 1);
    need_prompt = 1;

    if (jobs_list[0].pid > 0) {
        /* hi ha un procés en foreground */

        if (strcmp(jobs_list[0].cmd, program_name) != 0) {
            /* i no és el mateix minishell: només comparam el argv[0] inicial, per tant ignoram
             * arguments */

            DEBUG_PRINT("\nctrlc() --> enviant SIGTERM a %d (%s)\n", jobs_list[0].pid,
                        jobs_list[0].cmd);

            if (kill(jobs_list[0].pid, SIGTERM) == -1) {
                fprintf(stderr, RED "%s: kill: %s\n" RESET, program_name, strerror(errno));
            }
        } else {
            DEBUG_PRINT("\nSenyal SIGTERM (15) no enviada: el procés en foreground és el shell");
        }
    } else {
        DEBUG_PRINT("\nSenyal SIGTERM (15) no enviada: no hi ha cap procés en foreground");
    }
}

/*
 * handler per SIGTSTP (C-z)
 * enviar un senyal SIGSTOP al procés en foreground (si existeix i no és el propi minishel
 * nestejat) causant la seva detenció.
 */
void ctrlz(int signum) {
    (void)signum;
    signal(SIGTSTP, ctrlz); /* reassignam el hanlder al senyal */

    /* fer q hi hagi un salt de línia en fer un C-z */
    write(STDOUT_FILENO, "\n", 1);
    need_prompt = 1;

    if (jobs_list[0].pid <= 0) {
        /* si no hi ha procés en fg */
        DEBUG_PRINT("\nSIGSTOP no enviada: no hay proceso en foreground\n");
        return;
    }

    if (strcmp(jobs_list[0].cmd, program_name) == 0) {
        /* si som noltros mateixos */
        DEBUG_PRINT("\nSIGSTOP no enviada: el proceso en foreground es el shell\n");
        return;
    }

    if (kill(jobs_list[0].pid, SIGSTOP) == -1) {
        fprintf(stderr, RED "%s: kill: %s\n" RESET, program_name, strerror(errno));
        return;
    }

    DEBUG_PRINT("\nctrlz() --> SIGSTOP enviada a %d (%s)\n", jobs_list[0].pid, jobs_list[0].cmd);

    jobs_list[0].estat = DETINGUT;
    jobs_list_add(jobs_list[0].pid, DETINGUT, jobs_list[0].cmd);

    /* reset del fg: treu a launch_external() del pause() */
    jobs_list[0].pid = 0;
    jobs_list[0].estat = NINGUN;
    memset(jobs_list[0].cmd, '\0', sizeof(jobs_list[0].cmd));
}

/*
 * es crida per SIGCHLD i elimina el PID del fill de la llista de jobs
 */
void reaper(int signum) {
    (void)signum; //  signum = SIGCHLD és l'únic cas possible

    // ho tornam a posar perque a vegades quan acaba reaper es desasigna de SIGCHILD
    signal(SIGCHLD, reaper);

    DEBUG_PRINT("\nreaper() --> Rebut senyal %d\n", signum); // el senyal 17 és SIGCHILD

    /* pid_t waitpid(pid_t pid, int *_Nullable wstatus, int options) waitpid
     * retorna el PID del procés que ha acabat WNOHANG fa que el procés no es
     * bloqueji */

    pid_t ended;
    int status;
    while ((ended = waitpid(-1, &status, WNOHANG)) > 0) {
        if (ended == jobs_list[0].pid) {
            jobs_list[0].pid = 0;
            jobs_list[0].estat = FINALITZAT; /* a s enunciat demana que sigui estat
                                         finalitzat */
            memset(jobs_list[0].cmd, '\0', sizeof(jobs_list[0].cmd));
        } else {
            int pos = jobs_list_find(ended);
            if (pos > 0) {
                int st = WIFEXITED(status)     ? WEXITSTATUS(status)
                         : WIFSIGNALED(status) ? WTERMSIG(status)
                                               : 0;
                /* aquí sí mostrar dades per stdout */
                fprintf(stdout, "\nFinalitzat PID %d (%s) a jobs_list[%d] amb status %d\n", ended,
                        jobs_list[pos].cmd, pos, st);
                fflush(stdout);
                jobs_list_remove(pos);
                need_prompt = 1;
            }
        }
        DEBUG_PRINT("reaper() --> Enterrat procés amb PID %d. \n", ended);
    }
}

/*
 * Comprova si és background a partir de la llista d'args i si hi ha un `&`.
 * retorna 1 si és background i treu el darrer element de la llista d'args, que
 * és el ampersand.
 */
int is_background(char **args) {
    int i = 0;
    while (args[i] != NULL)
        i++;
    if (i > 0 && strcmp(args[i - 1], "&") == 0) {
        args[i - 1] = NULL; /* execvp() no ha de rebre el '&' */
        return 1;
    }
    return 0;
}

/*
 * afegeix un job a la taula i actualitza
 * retorna MISHI_ERR si hi ha massa jobs
 * retorna MISHI_OK altrament
 */
int jobs_list_add(pid_t pid, char estado, char *cmd) {

    if (n_jobs >= N_JOBS - 1) {
        /* índexs vàlids: 1..N_JOBS-1 */
        fprintf(stderr, RED "%s: too many jobs\n" RESET, program_name);
        return MISHI_ERR;
    }

    n_jobs++;
    jobs_list[n_jobs].pid = pid;
    jobs_list[n_jobs].estat = estado;
    strncpy(jobs_list[n_jobs].cmd, cmd, COMMAND_LINE_SIZE - 1);
    jobs_list[n_jobs].cmd[COMMAND_LINE_SIZE - 1] = '\0';

    fprintf(stdout, "[%d] %d\t%c\t%s\n", n_jobs, pid, estado, jobs_list[n_jobs].cmd);
    fflush(stdout);

    return MISHI_OK;
}

/*
 * cerca el pid a la llista i retorna el seu índex.
 * Si no es troba, retorna -1
 */
int jobs_list_find(pid_t pid) {
    for (int i = 1; i <= n_jobs; i++) {
        if (jobs_list[i].pid == pid)
            return i;
    }
    return -1;
}

/*
 * elimina un procés de la taula donat el seu índex.
 * mou el registre del darrer procés a la posició del que s'elimina
 * si l'índex no és valid, retorna MISHI_ERR,
 * retorna MISHI_OK altrament
 */
int jobs_list_remove(int pos) {
    if (pos < 1 || pos > n_jobs)
        return MISHI_ERR;

    if (pos != n_jobs) {
        /* el darrer ocupa el forat */
        jobs_list[pos] = jobs_list[n_jobs];
    }

    memset(&jobs_list[n_jobs], 0, sizeof(jobs_list[n_jobs]));
    jobs_list[n_jobs].estat = NINGUN;

    n_jobs--;
    return MISHI_OK;
}

/* ------------------- colors ------------------- */
/* https://en.wikipedia.org/wiki/ANSI_escape_code
 * https://en.wikipedia.org/wiki/HSL_and_HSV
 * https://no-color.org/
 */

/*
 * converteix un to (0..359) a RGB amb saturació i valor màxims
 */
void hue_to_rgb(int h, int *r, int *g, int *b) {
    hue_offset += 15;
    int max_val = 220; // 255 és uuna mica massa
    int min_val = 60;  // 0 tb
    h = (h + hue_offset) % 360;
    int up = max_val * (h % 60) / 60;
    int down = max_val - up;

    switch (h / 60) {
        case 0:
            *r = max_val;
            *g = up;
            *b = min_val;
            break;
        case 1:
            *r = down;
            *g = max_val;
            *b = min_val;
            break;
        case 2:
            *r = min_val;
            *g = max_val;
            *b = up;
            break;
        case 3:
            *r = min_val;
            *g = down;
            *b = max_val;
            break;
        case 4:
            *r = up;
            *g = min_val;
            *b = max_val;
            break;
        default:
            *r = max_val;
            *g = min_val;
            *b = down;
            break;
    }
}

/* compta caràcters visibles (sense espais ni bytes de continuació UTF-8) */
size_t visible_len(const char *s) {
    size_t n = 0;
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;
        if (c != ' ' && (c & 0xC0) != 0x80)
            n++;
    }
    return n;
}

/*
 * escriu `s` amb un degradat: el tó va de 0 (vermell) a 300 (magenta)
 * repartit entre `total` caràcters visibles. `*idx` continua entre crides.
 */
void print_gradient(const char *s, size_t *idx, size_t total, int bold) {
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;

        if (c == ' ') {
            putchar(c);
            continue;
        }
        if ((c & 0xC0) != 0x80) { /* primer byte d'un caràcter */
            int h = total > 1 ? (int)(*idx * 300 / (total - 1)) : 0;
            int r, g, b;
            hue_to_rgb(h, &r, &g, &b);
            printf("%s\x1b[38;2;%d;%d;%dm", bold ? BOLD : "", r, g, b);
            (*idx)++;
        }
        putchar(c);
    }
    printf(RESET);
}

/*
 * escriu `s` char a char, amb un color diferent cada vegada.
 * `*idx` guarda la posició dins l'arc perquè continuï entre crides.
 */
void print_rainbow(const char *s, size_t *idx, int bold) {
    for (; *s != '\0'; s++) {
        unsigned char c = (unsigned char)*s;

        if (c == ' ') {
            putchar(c);
            continue;
        }
        /* no tallar un UTF-8 */
        if ((c & 0xC0) != 0x80) {
            printf("%s%s", bold ? BOLD : "", rainbow[(*idx)++ % ARRAY_LEN(rainbow)]);
        }
        putchar(c);
    }
    printf(RESET);
}
