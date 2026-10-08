/*
    118098 - Afonso Sopa
    118513 - Pedro Trindade
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int main(int argc, char *argv[]) {

    if (argc < 2 || (argc < 3 && strcmp(argv[1], "--even") == 0)) {
        printf("Necessário: %s [--even] <ficheiro1> [ficheiro2] ...\n", argv[0]);
        return EXIT_FAILURE;
    }

    /* Novas variáveis de estado*/
    int i = 1;
    int is_even = 0;


    int num_files = argc - 1;
    int succeeded = 0, failed = 0;


    /* Caso seja chamado --even, atualiza onde deve ser começada a contagem (i), muda a variável de estado (is_even) e compensa a quantidade de ficheiros */
    if (strcmp(argv[1], "--even") == 0) {
        i++;
        is_even = 1;
        num_files--;
    }

    for (; i < argc; i++) {
        pid_t pid = fork();

        if (pid < 0) {
            perror("fork");
            exit(EXIT_FAILURE);
        }
        else if (pid == 0) {
            printf("Getting ready to process %s...\n", argv[i]);
            execl("/usr/bin/wc", "wc", "-l", argv[i], (char *) NULL);
            perror("execl");
            _exit(127);
        }
    }

    for (int i = 0; i < num_files; i++) {
        int status;
        wait(&status);

        if (WIFEXITED(status) && WEXITSTATUS(status) == 0)
            succeeded++;
        else
            failed++;
    }

    printf("%d files\n", num_files);
    printf("%d succeeded\n", succeeded);
    printf("%d failed\n", failed);


    /* Caso seja chamado --even (is_even = 1), verifica se succeeded é par e dá print de OK ou FAIL dependendo do valor*/
    if (is_even == 1) {
        if (succeeded % 2 == 0) {
            printf("OK\n");
        }
        else {
            printf("FAIL\n");
        }
    }

    return EXIT_SUCCESS;
}