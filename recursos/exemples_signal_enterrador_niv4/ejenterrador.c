/* ejenterrador.c - ejemplo de función enterrador - Adelaida Delgado */

#define NUM_HIJOS 10

#include <signal.h>  // signal()
#include <stdio.h>   // print(), fprintf()
#include <stdlib.h>  // exit()
#include <unistd.h>  // fork(), getpid(), sleep(), pause()
#include <sys/wait.h>  // waitpid()

#define RESET "\033[0m"
#define GRIS "\x1b[37m"
#define ROJO "\x1b[31m"
#define AZUL "\x1b[34m"

static int acabados=0; //variable global para contabilizar procesos acabados


// Creamos la función enterrador que tratará los procesos zombies:
void reaper(int signum) {
	
	signal(SIGCHLD, reaper); 
	pid_t ended;
	
	
	printf(GRIS "reaper()→ Recibida señal %d.\n" RESET, signum); // la señal 17 es SIGCHILD
		
	while ((ended=waitpid(-1, NULL, WNOHANG))>0) {

		acabados++;
		printf(GRIS "reaper()→ Enterrado proceso con PID %d. Total acabados: %d\n" RESET, ended, acabados);

	}	
}

int main() {
	int hijo;
	pid_t pid;
	//Asociamos la función reaper a la señal de finalización de proceso:
	signal(SIGCHLD, reaper); 
	
	for (hijo=1; hijo<=NUM_HIJOS; hijo++) {
		pid=fork();
		if (pid==0) { //hijo (!pid)
			printf(AZUL "Soy el hijo nº %d, mi PID es %d\n" RESET, hijo, getpid());
			usleep(10); 
			exit(EXIT_SUCCESS);
		} else if (pid<0) {
			fprintf(stderr, ROJO "Error en iteración %d\n" RESET, hijo);
			exit(-1);
		}
		usleep(80); 
	}
		
	//Tendremos que permitir que el padre espere por todos los hijos:
	while (acabados < NUM_HIJOS) {
		pause();
	}
	
	printf(AZUL "Total de procesos acabados: %d\n" RESET, acabados);
 	return EXIT_SUCCESS;
}


