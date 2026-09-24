#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int main(int argc, char *argv[]) {

    if (argc < 2) {
        fprintf(stderr, "Uso: %s <ficheiro1> [ficheiro2] ...\n", argv[0]);
        return EXIT_FAILURE;
    }

    int num_files = argc - 1;
    int succeeded = 0, failed = 0;

    for (int i = 1; i < argc; i++) {
        pid_t pid = fork();

        if (pid < 0) {
            perror("fork");
            exit(EXIT_FAILURE);
        }
        else if (pid == 0) {
            execl("/bin/wc", "wc", "-l", argv[i], (char *) NULL);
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

    return EXIT_SUCCESS;
}