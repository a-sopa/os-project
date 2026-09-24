#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int main(int argc, char *argv[]) {
    pid_t pid;

    switch(pid = fork()){
    case -1:
        // ERRO
        perror("fork error");
        return EXIT_FAILURE;

    case 0:
        // PROCESSO FILHO
        printf("Getting ready to process %s...\n", argv[1]);
        sleep(5);
        exit(EXIT_SUCCESS);
    default:

        // PROCESSO PAI
        printf("Processo Pai (PID: %d)\n", getpid());
        wait(NULL); 
    
    }   
    return EXIT_SUCCESS;
}