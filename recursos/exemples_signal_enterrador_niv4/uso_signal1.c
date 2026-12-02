/* uso_signal1.c - ejemplo manejador SIGINT - Adelaida Delgado*/
#include <unistd.h>
#include <signal.h>
#include <sys/types.h>
#include <stdio.h>
#include <stdlib.h>
 
// Esta función es la que vamos a usar como manejador de la señal SIGINT
void despedida(int signum) {
	pid_t pid;
	
	signal(SIGINT, SIG_DFL);
	puts("Me has interrumpido al pulsar Ctrl+C\n");
	pid=getpid();
	printf("Así que yo, proceso %d, me despido\n", pid);

 	if (kill(pid, SIGINT)==0) {
        fprintf(stderr, "\nSeñal %d enviada a %d", signum,  getpid());
    } else {
        perror("kill");
        exit(-1);
	} 

}
 
int main() {
 
	// Asociamos la señal SIGINT (Ctrl+C) con la funcion despedida()
	signal(SIGINT, despedida);
 
	// Comenzamos un bucle que hará que el programa muestre sin
	// parar el mensaje "Me aburro esperando una señal"
 	while(1) {
	 	printf("Me aburro esperando una señal\n");
	} 

	// El bucle se puede substituir por pause();
	//pause();
}
