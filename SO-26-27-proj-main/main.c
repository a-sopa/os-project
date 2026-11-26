#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <pthread.h>
#include <sys/types.h>
#include <sys/stat.h>

#include "parser.h"
#include "datacenter.h"
#include "constants.h"
#include "datacenter_utils.h"
#include "filesystem.h"
#include "common.h"

//RUN CODE: ./cloudIST 4 64 500 32 5 ./config_files 4

int main(int argc, char **argv){
	DataCenter dc;
	datacenter_init(&dc);
	pthread_t cleaner;

	if (argc != 8) {
	fprintf(stderr, "Usage: %s <servers> <ram> <disk> <cpus> <local_cores> <max_clients> <reg_fifo_name>\n", argv[0]);
	return 1;
  }

	size_t servers;
	size_t ram;
	size_t disk;
	double cpu;
	size_t num_cores;
	size_t max_clients;
	char reg_fifo_path_name[MAX_PIPE_PATH_LENGTH];
	
	if (parse_size_t_arg(argv[1], &servers) != 0 || 
			parse_size_t_arg(argv[2], &ram) != 0 ||
			parse_size_t_arg(argv[3], &disk) != 0 ||
			parse_double_arg(argv[4], &cpu) != 0 ||
			parse_size_t_arg(argv[5], &num_cores) != 0 ||
			parse_size_t_arg(argv[6], &max_clients) != 0||
			argv[7] == NULL || argv[7][0] == '\0'){
		fprintf(stderr, "Invalid command line arguments.\n");
		return 1;
	}

	Resources resources = {
	.ram = ram,
	.disk = disk,
	.cpu = cpu
	};

	snprintf(reg_fifo_path_name, sizeof(reg_fifo_path_name), "%s", argv[7]);

	if(datacenter_configure(&dc, servers, &resources, max_clients, argv[6]) != 0){
		fprintf(stderr, "Failed to configure Data Center.\n");
		datacenter_destroy(&dc);
		return 1;
	}
	dc.local_cores = num_cores;


	/*-------REGISTER FIFO-------*/
	unlink(reg_fifo_path_name);
	mkfifo(reg_fifo_path_name, MKFIFO_PERMISSION);

	int rf = open(reg_fifo_path_name, O_RDONLY); //Server reads fifo
	if (rf == -1){
		perror("Error: Open register fifo");
		exit(EXIT_FAILURE);
	}

	Registration registration;
	int result = read_all(rf, &registration, sizeof(registration));

	if (result == 1){
		perror("Error: Reading register fifo");
		exit(EXIT_FAILURE);
	}


	//Cria a thread de limpeza das VMs
	if(pthread_create(&cleaner, NULL, vm_cleaner_thread, &dc) != 0){
		fprintf(stderr, "Failed to create cleaner thread.\n");
		datacenter_destroy(&dc);
		return 1;
	}

	struct dirent **fileList; //Ponteiro para array de ponteiros
	int num_files = get_conf_files(argv[6], &fileList); //Ler a diretoria

	if (num_files < 0){
		perror("Erro ao ler a diretoria");
		datacenter_destroy(&dc);
		return EXIT_FAILURE;
	}
	
	dc.fileList = fileList;
	dc.num_conf_files = (size_t)num_files;
	dc.next_conf_index = 0;
	
	//Alocar memória das worker threads
	pthread_t *workers = malloc(sizeof(pthread_t) * max_clients);
	if (workers == NULL){
		fprintf(stderr, "Failed to alocate memory for the worker threads!\n");
		free_list(fileList, num_files);
		datacenter_destroy(&dc);
		return 1;
	}

	//Criar as threads
	for (size_t i = 0; i < max_clients; i++){
		if (pthread_create(&workers[i], NULL, vm_worker_thread, &dc) != 0){
			fprintf(stderr, "Failed to create worker thread %ld\n", i);
		}
	}

	//Aguardar que as worker threads terminem de processar os ficheiros
	for (size_t i = 0; i < max_clients; i++){
		pthread_join(workers[i], NULL);
	}

	//Esperar que todas as VMs terminem e parar a thread de limpeza
	pthread_mutex_lock(&dc.mutex);
	while (dc.active_vms > 0)
		pthread_cond_wait(&dc.all_done, &dc.mutex);

	dc.shutting_down = 1;
	pthread_cond_signal(&dc.cond);
	pthread_mutex_unlock(&dc.mutex);

	pthread_join(cleaner, NULL);

	//Libertar memória
	free(workers);
	free_list(fileList, num_files);
	datacenter_destroy(&dc);
	
	return 0;
}