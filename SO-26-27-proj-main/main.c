#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <dirent.h>
#include <fcntl.h>
#include <string.h>
#include <pthread.h>

#include "parser.h"
#include "datacenter.h"
#include "constants.h"
#include "datacenter_utils.h"

//RUN CODE: ./cloudIST 4 64 500 32 5 ./config_files 4
// -> Redirecionar o stdout para dev/null para nao aparecer prints no terminal


int main(int argc, char **argv){
	DataCenter dc;
	datacenter_init(&dc);
	pthread_t cleaner;

	if (argc != 8) {
    fprintf(stderr, "Usage: %s <servers> <ram> <disk> <cpus> <local_cores> <input_dir> <max_threads>\n", argv[0]);
    return 1;
  }

	size_t servers;
	size_t ram;
	size_t disk;
	double cpu;
	size_t num_cores;
	size_t max_threads;
	
	if (parse_size_t_arg(argv[1], &servers) != 0 || 
			parse_size_t_arg(argv[2], &ram) != 0 ||
			parse_size_t_arg(argv[3], &disk) != 0 ||
			parse_double_arg(argv[4], &cpu) != 0 ||
			parse_size_t_arg(argv[5], &num_cores) != 0 ||
			path_exists(argv[6]) == 0 ||
			parse_size_t_arg(argv[7], &max_threads) != 0) {
		fprintf(stderr, "Invalid command line arguments.\n");
		return 1;
	}

	Resources resources = {
    .ram = ram,
    .disk = disk,
    .cpu = cpu
	};

	if(datacenter_configure(&dc, servers, &resources, max_threads, argv[6]) != 0){
		fprintf(stderr, "Failed to configure Data Center.\n");
		return 1;
	}
	dc.local_cores = num_cores;

	//Cria a thread de limpeza das VMs
	if(pthread_create(&cleaner, NULL, vm_cleaner_thread, &dc) != 0){
		fprintf(stderr, "Failed to create cleaner thread.\n");
		return 1;
	}

	struct dirent **fileList; //Ponteiro para array de ponteiros
	int num_files = get_conf_files(argv[6], &fileList); //Ler a diretoria

	if (num_files < 0){
		perror("Erro ao ler a diretoria");
		return EXIT_FAILURE;
	}
	
	/*---------------------------------
	TESTE ORGANIZACAO FICHEIROS CONF
	if (num_files == 0){
		printf("NO Files Found\n");
	}
	
	for(int i = 0; i < num_files; i++){
		printf(" %d: %s\n", i+1, fileList[i]->d_name);
	}
	---------------------------------*/

	for (int i = 0; i < num_files; i++){
		char filepath[MAX_PATH_SIZE];
		
		//Create the full path for the file
		snprintf(filepath, sizeof(filepath), "%s/%s", argv[6], fileList[i]->d_name);
		
		int fd = open(filepath, O_RDONLY); //Open the file

		if (fd < 0){
			perror("Erro ao abrir o ficheiro");
			return EXIT_FAILURE;
		}

		int file_finished = 0;
		while(!file_finished){
			switch (get_next_command(fd)){ //Getting the command line from the file
				case CMD_DEFINE: {
					VMType vmtype;

					if (parse_define(fd, &vmtype) != 0) {
						fprintf(stderr, "Invalid define command. See H (help) for usage.\n");
						continue;
					}

					if(datacenter_define_VM(&dc, &vmtype) != 0){
						fprintf(stderr, "Failed to define VM.\n");
						continue;
					}

					printf("VM successfully defined!\n");

					break;
				}

				case CMD_RESERVE: {
					Reservation reservation = {0};

					size_t num_items = parse_reserve(fd, &reservation, MAX_RESERVATIONS_ITEMS);

					if (num_items == 0) {
						fprintf(stderr, "Invalid reserve command. See H (help) for usage.\n");
						continue;
					}

					if (datacenter_reserve(&dc, &reservation) != 0) {
						fprintf(stderr, "Failed to reserve VMs.\n");
						continue;
					}

					printf("Reservation made successfully!\n");

					break;
				}

				case CMD_EXECUTE:
					char id[MAX_STRING_SIZE];

					if(parse_execute(fd, id) != 0){
						fprintf(stderr, "Invalid execute command. See H (help) for usage.\n");
						continue;
					}

					if (datacenter_execute(&dc, id) != 0) {
						fprintf(stderr, "Failed to execute reservation.\n");
						continue;
					}

					printf("Finished reservation execution!\n");

					break;

				case CMD_LIST:
					if (datacenter_list(&dc) != 0) {
						fprintf(stderr, "Failed to list VMs.\n");
						continue;
					}

					break;

				case CMD_WAIT:
					unsigned int delay;

					if(parse_wait(fd, &delay) != 0){
						fprintf(stderr, "Invalid wait command. See H (help) for usage.\n");
						continue;
					}

					datacenter_wait(delay);
					break;

				case CMD_INVALID:
					fprintf(stderr, "Invalid Command. See H (help) for usage.\n");
					break;

				case CMD_HELP:
					printf(
						"Spaces between arguments are allowed, but not after command end.\n"
						"Available commands:\n"
						" D <VM_TYPE_ID> <INPUT_FOLDER> <EXECUTABLE_PATH> <RAM_NEEDED> <DISK_NEEDED> <VCPU_NEEDED_COUNT>\n"
						" R <RESERVATION_ID> [<VM_TYPE_ID> <COUNT> <SERVER_ID>]+\n"
						" A <RESERVATION_ID>\n"
						" L\n"
						" E <DELAY_MS>\n"
						" H\n"
					);
					break;

				case CMD_EMPTY:
					break;

				case EOC:
					file_finished = 1;
					break;
			}
		}
	close(fd);
	free(fileList[i]);
	}
	free(fileList);
	datacenter_destroy(&dc);
	return 0;
}