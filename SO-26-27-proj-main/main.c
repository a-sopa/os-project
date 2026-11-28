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
#include "api.h"

//RUN CODE: ./cloudIST 4 64 500 32 4 2 /tmp/reg_fifo

int main(int argc, char **argv){
	DataCenter dc = {0};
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
	
	/*-------INPUT PARSING-------*/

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

	if(datacenter_configure(&dc, servers, &resources, max_clients) != 0){
		fprintf(stderr, "Failed to configure Data Center.\n");
		datacenter_destroy(&dc);
		return 1;
	}
	dc.local_cores = num_cores;

	/*-------CREATE THREADS-------*/
	//Cria a thread de limpeza das VMs
	if(pthread_create(&cleaner, NULL, vm_cleaner_thread, &dc) != 0){
		fprintf(stderr, "Failed to create cleaner thread.\n");
		datacenter_destroy(&dc);
		return 1;
	}

	//Alocar memória das worker threads
	pthread_t *workers = malloc(sizeof(pthread_t) * max_clients);
	if (workers == NULL){
		fprintf(stderr, "Failed to alocate memory for the worker threads!\n");
		datacenter_destroy(&dc);
		return 1;
	}

	//Criar todas as worker threads 
	for (size_t i = 0; i < max_clients; i++){
		if (pthread_create(&workers[i], NULL, vm_worker_thread, &dc) != 0){
			fprintf(stderr, "Failed to create worker thread %ld\n", i);
		}
	}

	/*-------REGISTER FIFO-------*/
	unlink(reg_fifo_path_name);
	if (mkfifo(reg_fifo_path_name, MKFIFO_PERMISSION) == -1){
		perror("Error: Couldn't create register fifo");
		return 1;
	}

	int rf = open(reg_fifo_path_name, O_RDWR); //Server reads fifo
	if (rf == -1){
		perror("Error: Open register fifo");
		exit(EXIT_FAILURE);
	}

	Registration registration;
	while (1){
		if (read_all(rf, &registration, sizeof(registration)) == -1){
			perror("Error: Reading register fifo");
			exit(EXIT_FAILURE);
		}

		// pthread_mutex_lock(&dc.reg_mutex);

		// while(dc.reg_count == dc.reg_capacity){ //The buffer is full
		// 	pthread_cond_wait(&dc.reg_not_full, &dc.reg_mutex); //Wait
		// }

		// dc.cp_buffer[dc.reg_tail] = registration; //Save the registration in the buffer

		// dc.reg_tail = (dc.reg_tail + 1) % dc.reg_capacity; //Increase the index in the circular array
		// dc.reg_count++; //Increase the register counter

		// pthread_cond_signal(&dc.reg_not_empty); //Signal that the register is not empty
		// pthread_mutex_unlock(&dc.reg_mutex);

		printf("%d %s %s %u\n", registration.opcode, registration.request_pipe_name, registration.response_pipe_name, registration.client_id); //TESTE
		
		handle_client(&dc, &registration);
	}

	/*-------WORKER THREADS WORKING-------*/
	//Aguardar que as worker threads terminem de processar os pedidos dos clientes
	for (size_t i = 0; i < max_clients; i++){
		pthread_join(workers[i], NULL);
	}
	
	/*-------CLEANING THE MEMORY-------*/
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
	datacenter_destroy(&dc);
	
	return 0;
}