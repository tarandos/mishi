/*
 * Novembre 2026
 *
 * Minishell Sistemes Operatius, nivell 4.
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

/* =-------------------= configuracions =-------------------= */
#define MISHI_OK     0
#define MISHI_ERR    -1
#define MISHI_EOF    2

#define MAX_PATH_LEN      128
#define COMMAND_LINE_SIZE 1024
#define ARGS_SIZE         64
#define N_JOBS			  64
#define TOKEN_DELIMITER   " \t\r\n"

/* Així podem activar/desactivar prints de debug fàcilment */
#define DEBUG

#define RED     "\x1b[31m"
#define GREEN   "\x1b[32m"
#define BLUE    "\x1b[34m"
#define GRAY    "\x1B[38;2;176;174;174m"
#define RESET   "\x1b[0m"
#define BOLD    "\x1b[1m"

/* =-------------------= macros =-------------------= */

/* https://stackoverflow.com/a/1941336 */
#ifdef DEBUG
#define DEBUG_PRINT(...) fprintf(stderr, __VA_ARGS__)
#else
#define DEBUG_PRINT(...) do {} while (0)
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
    char estat; /* guarda char d'estat (veure enum estat_job a continuació) */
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
     FINALITZAT='F',
};

/* =-------------------= prototips =-------------------= */
int execute(char **args);
int execute_line(char *line);
int launch_external(char **args);
int print_prompt();
char *read_line(char *line);
int parse_args(char *line, char **args);
void strip_newline(char *line);

/* Builtins */
int internal_bg(char **args);
int internal_cd(char **args);
int internal_exit(char **args);
int internal_export(char **args);
int internal_fg(char **args);
int internal_help(char **args); // no feia falta ficar-la però era fàcil d afegir
int internal_jobs(char **args);
int internal_source(char **args);

/* signal handlers */
void reaper(int signum);
void ctrlc(int signum);

/* =-------------------= globals =-------------------= */

/* array que guarda tots els builtins disponibles (nom i punter a la funció) */
struct builtin builtins[] = {
    { "cd"     , internal_cd},
    { "exit"   , internal_exit},
    { "export" , internal_export },
    { "fg"     , internal_fg },
    { "help"   , internal_help},
    { "jobs"   , internal_jobs },
    { "source" , internal_source },
    { "." 	   , internal_source }, // alias com a bash
};

struct info_job jobs_list[N_JOBS];
unsigned int n_jobs = 0;

/* nom del programa, es popula amb `argv[0]` a l'inici del programa */
char program_name[COMMAND_LINE_SIZE];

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
    signal(SIGINT, ctrlc);   // SIGCHLD --> senyal de que es tira ctrl + c

    // bucle principal
    while (1) {
        char *ptr = read_line(line);

        if (ptr == NULL) {
            if (feof(stdin)) {
                internal_exit(NULL);
            }

            /* crec q el fgets() ens mata el shell quan feim C-c */
            if (errno == EINTR) {
                /* ha interromput un senyal, no és un error */
                clearerr(stdin); // treim s error
                printf("\n");
                continue;
            }

            fprintf(stderr, "%s: %s\n", program_name, strerror(errno));
            return MISHI_ERR; // fallo del fgets()
        }

        DEBUG_PRINT("[read_line() -> ptr: %s]\n", ptr != NULL ? ptr : "(null)");
        DEBUG_PRINT("[read_line() -> line: %s]\n", line);

        status = execute_line(line);

        if (status == MISHI_ERR) {
            // fprintf(stderr, "%s: hi ha hagut un error\n", program_name);
            // return MISHI_ERR; /* no crec que faci falta sortir si cd falla */
        }
    }

    return MISHI_OK;
}

/*
 * comprova si es tracta d'un builtin (intenal_XXX)
 * i l'executa en cas que sí
 *
 * Retorna 0 (false) si no és un builtin
 */
int check_internal(char **args) {
    for (size_t i = 0; i < ARRAY_LEN(builtins); i++) {
        if (strcmp(args[0], builtins[i].name) == 0) {
            DEBUG_PRINT("[%s()]\n", builtins[i].name);
            if (builtins[i].func(args) != 1) {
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
 * retorna el valor de retorn de la comanda executada.
 */
int execute_line(char *line) {

    char *args[ARGS_SIZE] = {0};
    int n_args = parse_args(line, args);
    if (n_args == 0) {
        return MISHI_OK;
    }

#ifdef DEBUG /* mostrar args */
    fprintf(stderr, "[parse_args() -> ");
    for (int i = 0; args[i] != NULL; i++) {
        fprintf(stderr, " '%s'", args[i]);
    }
    fprintf(stderr, "]\n");
#endif // DEBUG

    /* OJO: check_internal() tb executa, no només checkeja */
    if (!check_internal(args)) {

        /* En cas de no ser una comanda interna, executa */
        launch_external(args);
    }

    return MISHI_OK;
}

/* reb llista de strings amb els arguments de cd i canvia el directori */
int internal_cd(char **args) {
    const char *target;

    if (args[1] == NULL) {
        /* cas que ens passen `cd` tot sol -> anar a $HOME */
        target = getenv("HOME");
        if (target == NULL) {
            fprintf(stderr, "%s: cd: HOME is not set\n", program_name);
            return MISHI_ERR;
        }
    } else if (args[2] != NULL) {
        /* cas que ens passen `cd` amb massa arguments */
        fprintf(stderr, "%s: cd: too many arguments\n", program_name);
        return MISHI_ERR;
    } else if (strncmp(args[1], "-", 1) == 0) {
        /* cas que ens passen `cd -` -> anar a $OLDPWD */
        target = getenv("OLDPWD");
        if (target == NULL) {
            fprintf(stderr, "%s: cd: OLDPWD is not set\n", program_name);
            return MISHI_ERR;
        }
    } else {
        /* tots els altres casos: `cd ex_dir` */
        target = args[1];
    }

    if (chdir(target) != 0) {
        fprintf(stderr, "%s: cd: %s: %s\n", program_name, target, strerror(errno));
        return MISHI_ERR;
    }

    /* Actualitzar PWD i OLDPWD. */
    char buf[MAX_PATH_LEN];
    if (getcwd(buf, sizeof buf) == NULL) {
        fprintf(stderr, "%s: cd: getcwd: %s\n", program_name, strerror(errno));
        return MISHI_ERR;
    }

    const char *old_pwd = getenv("PWD");
    if (old_pwd != NULL && setenv("OLDPWD", old_pwd, 1) != 0) {
        fprintf(stderr, "%s: cd: setenv: %s\n", program_name, strerror(errno));
        return MISHI_ERR;
    }

    if (setenv("PWD", buf, 1) != 0) {
        fprintf(stderr, "%s: cd: setenv: %s\n", program_name, strerror(errno));
        return MISHI_ERR;
    }

    return MISHI_OK;
}

/* reactiva un procés en el background */
int internal_bg(char **args) {
    // TODO
    (void)args;
    return MISHI_OK;
}

/* atura execució */
int internal_exit(char **args) {
    (void)args;
    printf("adéu!\n");
    exit(0);
}

/* defineix el valor d'una variable d'entorn */
int internal_export(char **args) {
    if (args[1] == NULL) {
        fprintf(stderr, "%s: export: falten arguments", program_name);
        return MISHI_ERR;
    }

    /* dins args[1] tenim 'KEY=VALUE' */
    char *key_ptr = strtok(args[1], "=");
    char *value_ptr = strtok(NULL, "=");

    if (value_ptr == NULL) {
        /* no s'ha trobat el '=' */
        fprintf(stderr, "%s: export: expected 'KEY=VALUE' argument syntax\n", program_name);
        return MISHI_ERR;
    }

    DEBUG_PRINT("args[1]: %s\n", args[1]);
    DEBUG_PRINT("key_ptr: %s\n", key_ptr);
    DEBUG_PRINT("value_ptr: %s\n", value_ptr);

    if (setenv(key_ptr, value_ptr, 1) == -1) {
        fprintf(stderr, "%s: export: %s\n", program_name, strerror(errno));
    }

    printf("$%s is now '%s'\n", key_ptr, getenv(key_ptr));
    return MISHI_OK;
}

/* reanuda un procés en el foreground */
int internal_fg(char **args) {
    // TODO
    (void)args;
    return MISHI_OK;
}

/* mostra els processos aturats o en background */
int internal_jobs(char **args) {
    // TODO
    (void)args;
    return MISHI_OK;
}

/* Imprimeix els builtins que tenim */
int internal_help(char **args) {
    (void)args;

    printf("Built-in commands: \n");
    printf("------------------ \n");
    for (size_t i = 0; i < ARRAY_LEN(builtins); i++) {
        printf("%s ", builtins[i].name);
    }
    printf("\n");
    return MISHI_OK;
}

/* executa línies de fitxers */
int internal_source(char **args) {
    /* comprovam la línia */
    if ((args[1] == NULL) || (args[2] != NULL)) {
        fprintf(stderr, "ERROR SINTAXIS \n source: source [FILE]");
        return MISHI_ERR;
    }

    /* si hem arribat aquí vol dir que tenim source amb més d'un argument */
    FILE *file = fopen(args[1], "r");
    if (file == NULL) {
        fprintf(stderr, "%s: source: %s: %s\n", program_name, args[1], strerror(errno));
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

/*
 * es crida per SIGCHLD i elimina el PID del fill de la llista de jobs
 */
void reaper(int signum) {
    (void)signum; //  signum = SIGCHLD és l'únic cas possible

    // ho tornam a posar perque a vegades quan acaba reaper es desasigna de SIGCHILD
    signal(SIGCHLD, reaper);

    DEBUG_PRINT("reaper() --> Recibida señal %d.\n", signum); // el senyal 17 és SIGCHILD

    /* pid_t waitpid(pid_t pid, int *_Nullable wstatus, int options) waitpid
     * retorna el PID del procés que ha acabat WNOHANG fa que el procés no es
     * bloqueji */

    pid_t ended;
    while ((ended = waitpid(-1, NULL, WNOHANG)) > 0) { //

        if (ended == jobs_list[0].pid) {
            jobs_list[0].pid = 0;
            jobs_list[0].estat = FINALITZAT; /* a s enunciat demana que sigui estat
                                         finalitzat */
            memset(jobs_list[0].cmd, '\0', sizeof(jobs_list[0].cmd));
        }

        DEBUG_PRINT("Fill finalitzat, estat: %d\n", ended);
        DEBUG_PRINT("reaper() --> Enterrado proceso con PID %d. \n", ended);
    }
}

void ctrlc(int signum) {
    (void)signum;          // signum = SIGINT és l'únic cas possible
    signal(SIGINT, ctrlc); // x si es desassigna

    if (jobs_list[0].pid > 0) {
        /* hi ha un procés en foreground */

        if (strcmp(jobs_list[0].cmd, program_name) != 0) {
            /* i no és el mateix minishell */

            /* TODO:
             * és possible que si es llança el minishell amb arguments, el que
             * estigui a dins jobs_list[0].cmd no coincideixi amb el argv[0]
             * (que és el que hi ha dins program_name). Pentura s'hauria de
             * mirar només el primer token de jobs_list[0].cmd? */

            DEBUG_PRINT("\nctrlc() --> enviant SIGTERM a %d (%s)\n", jobs_list[0].pid,
                        jobs_list[0].cmd);

            if (kill(jobs_list[0].pid, SIGTERM) == -1) {
                fprintf(stderr, "%s: kill: %s\n", program_name, strerror(errno));
            }
        } else {
            DEBUG_PRINT("\nSenyal SIGTERM (15) no enviada: el procés en foreground és el shell\n");
        }
    } else {
        DEBUG_PRINT("\nSenyal SIGTERM (15) no enviada: no hi ha cap procés en foreground\n");
    }
}

/*
 * executa una comanda externa:
 * fa un fork, el nou fill executa la comanda amb execvp
 * si la comanda externa falla,
 * mostra missatge d'error per erno i fa un exit(-1)
 *
 * actualitza les dades de jobs_list amb els del procés fill del foreground
 * fins que passem de nivell i poguem tenir més d'un fill (TODO)
 *
 */
int launch_external(char **args) {
    pid_t pid;

    pid = fork(); /* a partir d'ara tenim 2 processos */

    if (pid == 0) { /* procés fill */

        // Indicar con signal() que se ignorará la señal SIGINT (cuando se
        // pulse C-c, el padre ejecutará el manejador ctrlc y enviará una señal
        // de acción equivalente al hijo para abortarlo, SIGTERM, mediante la
        // función kill(), pero sólo si el comando se está ejecutando en primer
        // plano).
        signal(SIGINT, SIG_IGN);

#ifdef DEBUG
        pid_t ppid = getppid();
        DEBUG_PRINT("PID pare:\t%d\n", ppid);
#endif

        /* execvp() executa els arguments */
        if (execvp(args[0], args) == -1) {
            fprintf(stderr, "%s: %s\n", args[0], strerror(errno));
            exit(EXIT_FAILURE); /* Si retorna, mata el fill */
        }
    } else if (pid < 0) {
        /* -1 és un error de fork() */
        fprintf(stderr, "%s: %s\n", program_name, strerror(errno));
        return MISHI_ERR;
    } else {
        /* procés pare: actualiza estats de jobs_list[0] */
        jobs_list[0].pid = pid;
        jobs_list[0].estat = EXECUTANT;
        memset(jobs_list[0].cmd, '\0', sizeof(jobs_list[0].cmd));

        /* Recorre todos los argumentos del cmd y mete espacios */
        // TODO: enlloc d'això podem guardar la `line` inicial abans de ser dividida
        for (int i = 0; args[i] != NULL; i++) {
            // TODO: strncat enlloc d strcat
            strcat(jobs_list[0].cmd, args[i]);

            if (args[i + 1] != NULL) {
                strcat(jobs_list[0].cmd, " ");
            }
        }

        DEBUG_PRINT("PID fill: \t%d\n", pid);
        DEBUG_PRINT("Comanda del fill en primer pla (jobs_list[0].cmd): %s\n", jobs_list[0].cmd);

        /* procés pare, només espera que el fill acabi */

        // pause(); // espera a qualsevol senyal
        //  ^^^^ crec q això pot fallar en el cas que l'usuari fa C-c:
        //  Es fa C-c, el pare executa ctrlc, que fa kill(fill, SIGTERM) Aquest
        //  pause ja retornaria xq espera a qualsevol senyal i n'acaba de rebre
        //  un (SIGTERM). Llavors launch_external acaba i s'imprimeix el prompt
        //  i torna a llegir. Es pot re-executar i encara no està buit el
        //  jobs_list[0] xq el SIGCHLD tarda una mica més en arribar (quan el
        //  fill processa el SIGTERM) i el reaper neteja el jobs_list[0]
        //  després.
        //  Pentura és overkill però crec q és millor?:
        while (jobs_list[0].pid > 0) {
            pause();
        }

        // Si des-pausea del SIGTERM, s'espera xq encara està jobs_list[0].pid
        // != fins que el reaper ho fa net quan arriba el SIGCHLD.

        // hi ha un altre problema tb i és q pentura SIGCHLD arriba abans de
        // que el pare arribi fins al pause(), llavors el pare quedaria penjat
        // esperant un SIGCHLD que ja ha arribat i no es des-pausejaria. Tb pot
        // passar si arriba el SIGCHLD després de que es faci la comprovació
        // del while (...) i abans del pause().
    }

    return MISHI_OK;
}

/* imprimeix el prompt a partir de les variables d'entorn USER i PWD */
/* TODO (realment un nice-to-have): afegir suport per colors */
int print_prompt() {

    /* formatam la part de PWD que quedi guapo sense el $HOME */
    const char *pwd = getenv("PWD");
    const char *user = getenv("USER");
    const char *home = getenv("HOME");

    if (pwd == NULL)
        pwd = "";
    if (user == NULL)
        user = "";

    if (home != NULL && strncmp(pwd, home, strlen(home)) == 0) {
        printf("[%s :: ~%s] $ ", user, pwd + strlen(home));
    } else {
        printf("[%s :: %s] $ ", user, pwd);
    }
    return EXIT_SUCCESS;
}

/*
 * imprimeix el prompt i llegeix una línia de stdin
 *
 * retorna un punter a la línia llegida o NULL si hi ha un error o un EOF.
 */
char *read_line(char *line) {

    print_prompt();
    fflush(stdout);

    if (fgets(line, COMMAND_LINE_SIZE, stdin) == NULL) {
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
 * line es destrueix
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

/* sobreescriu el \n del final de `line` amb un '\0'*/
void strip_newline(char *line) { line[strcspn(line, "\n")] = '\0'; }
