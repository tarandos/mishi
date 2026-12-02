// uso_signal.c - Ejemplo de manejadores de señales SIGINT y SIGQUIT - Adelaida Delgado

#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

void ctrlc() {
	//signal(SIGINT, ctrlc);
	puts("\nCtrl+C pulsado");
}

void ctrl4() {
	puts("\nCtrl+4 pulsado: FIN");
	exit(EXIT_SUCCESS);  //provoca la salida del programa
}

int main() {
	signal(SIGINT, ctrlc); //Ctrl+C
	signal(SIGQUIT, ctrl4); //CTRL+4
	//sleep(1);
	puts("\nPrueba a pulsar Ctlr+C y comprobarás que no funciona.");
	puts("\nPara salir hay que pulsar Ctrl+4");
	while(1);
	//pause();
}

