#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

int run_wc(char *argv[]){
    int status;
    pid_t childPid;

    switch (childPid = fork()) {
    case -1: /* error */
        return -1;

    case 0: /* child */
        execl("/bin/wc", "wc", "-l", argv[1], (char *) NULL);

        _exit(127); 
    
    default: /* parent */
        printf("PID=%ld will wait for child %ld to terminate...\n",
               (long) getpid(), (long) childPid);
        if (waitpid(childPid, &status, 0) == -1)
            return -1;
        printf("PID=%ld (parent)\n", (long) getpid());
        
        return status;
    }
}

int main(int argc, char *argv[]){
    int status;

    status = run_wc(argv);

    if (status == -1) {
        perror("run_ls");
        return EXIT_FAILURE;
    }

    if (WIFEXITED(status))          // child terminated normally
        return WEXITSTATUS(status); // return the child's exit code

    return EXIT_FAILURE;
}