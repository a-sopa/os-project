#include "datacenter.h"
#include "datacenter_utils.h"
#include "constants.h"
#include "parser.h"
#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <sys/wait.h>
#include <sys/resource.h>

VMType *VMType_exists(DataCenter *dc, const char* type_id){
	for(size_t i = 0; i < dc->num_vm_types; i++){
		if(strncmp(type_id, dc->vm_types[i].id, MAX_STRING_SIZE) == 0){
			return &dc->vm_types[i];
		}
	}
	return NULL;
}

/**
 * Checks if a reservation with the given id already exists in the Data Center.
 * 
 * @param dc Pointer to Data Center.
 * @param reservation_id Id of the reservation being checked.
 * 
 * @return 1 if the reservation exists.
 * @return 0 if the reservation does not exist.
 */	
static int reservation_exists(DataCenter *dc, const char* reservation_id){
	for(size_t i = 0; i < dc->num_reservations; i++){
		if(strncmp(reservation_id, dc->reservations[i].id, MAX_STRING_SIZE) == 0){
			return 1;
		}
	}
	return 0;
}

int reservation_validate(DataCenter *dc, Reservation *reservation) {
	if(reservation_exists(dc, reservation->id)){
		fprintf(stderr, "Reservation with id %s already exists.\n", reservation->id);
		return 1;
	}

	Resources available[dc->num_servers];
	size_t hosted_count[dc->num_servers];
	size_t vms_count = 0;

	/* Copy current server resources and hosted_vms so we can simulate the allocation. */
	for (size_t i = 0; i < dc->num_servers; i++) {
		available[i] = dc->servers[i].available;
		hosted_count[i] = dc->servers[i].num_hosted_vms;
	}

	for (size_t i = 0; i < reservation->items_count; i++) {
		ReservationItem *item = &reservation->items[i];

		if (item->amount == 0) {
			fprintf(stderr, "Reservation item must request at least one VM.\n");
			return 1;
		}

		VMType *vm_type = VMType_exists(dc, item->vm_type_id);

		if(vm_type == NULL){
			fprintf(stderr, "VM of type %s does not exist\n", item->vm_type_id);
			return 1;
		}

		if (item->server_id == 0 || item->server_id > dc->num_servers) {
			fprintf(stderr, "Invalid server in reservation.\n");
			return 1;
		}

		for (size_t j = 0; j < item->amount; j++) {
			if(vms_count >= MAX_RESERVATION_VMS){
				fprintf(stderr, "Reached max of VMS for a reservation.\n");
				return 1;
			}
			
			if (hosted_count[item->server_id - 1] >= MAX_HOSTED_VMS) {
        fprintf(stderr,
                "Server \"%zu\" reached the maximum number of hosted VMs.\n",
                item->server_id);
        return 1; 
    	}

			if (!resources_can_fit(available[item->server_id-1], vm_type->required)) {
				fprintf(stderr, "Server \"%zu\" does not have enough resources.\n", item->server_id);
				return 1;
			}

			resources_sub(&available[item->server_id-1], vm_type->required);
			hosted_count[item->server_id-1]++;
			vms_count++; // One VM "reserved"
		}

		// Attach vm_type to item for later use.
		item->vm_type = vm_type;
	}

	return 0;
}

/**
 * Rolls back the changes made by a reservation operation.
 * 
 * @param reservation Pointer to the reservation being rolled back.
 * @param initial_vms Number of VMs that existed before the operation.
 */
static void reservation_rollback(Reservation *reservation, size_t initial_vms){
	while (reservation->num_vms > initial_vms) {
		VM *vm = reservation->vms[reservation->num_vms - 1];

		Server *server = vm->server;

		// Restore resources
		resources_add(&server->available, vm->type->required);

		// Remove VM from server hosted list
		server->num_hosted_vms--;

		server->hosted_vms[server->num_hosted_vms] = NULL;

		// Remove VM from reservation
		reservation->num_vms--;

		reservation->vms[reservation->num_vms] = NULL;

		free(vm);
	}
}

int reservation_commit(DataCenter *dc, Reservation *reservation){
	// Keep track of how many vms existed before.
	size_t initial_vms = reservation->num_vms;

	for (size_t i = 0; i < reservation->items_count; i++) {
		ReservationItem *item = &reservation->items[i];
		Server *server = &dc->servers[item->server_id - 1];

		for (size_t j = 0; j < item->amount; j++) {
			VM *new_vm = calloc(1, sizeof(VM));
			if (new_vm == NULL) {
				fprintf(stderr, "Failed to allocate VM.\n");
				reservation_rollback(reservation, initial_vms);
				return 1;
			}

			snprintf(new_vm->id,
				MAX_VM_ID_STRING,
				"%s_%zu",
				reservation->id,
				reservation->num_vms + 1
			);

			new_vm->type = item->vm_type;
			new_vm->server = server;
			new_vm->state = VM_STATE_RESERVED;

			resources_sub(&server->available, item->vm_type->required);

			server->hosted_vms[server->num_hosted_vms++] = new_vm;
			reservation->vms[reservation->num_vms++] = new_vm;
		}
	}

	reservation->state = RES_STATE_PENDING;

	return 0;
}

Reservation *find_pending_reservation(DataCenter *dc, const char *reservation_id) {
	Reservation *res = NULL;

	for (size_t i = 0; i < dc->num_reservations; i++) {
		if (strcmp(dc->reservations[i].id, reservation_id) == 0) {
			res = &dc->reservations[i];
			break;
		}
	}

	if (!res) {
		fprintf(stderr, "Reservation ID %s not found.\n", reservation_id);
		return NULL;
	}

	if (res->state != RES_STATE_PENDING) {
		fprintf(stderr, "Reservation ID %s is not in a pending state.\n", reservation_id);
		return NULL;
	}

	return res;
}

void vm_destroy(VM *vm) {
	Server *server = vm->server;
	
	// Return the VM resources back to the hosting server.
	resources_add(&server->available, vm->type->required);

	// Remove the VM from the server's hosted VM list.
	for (size_t j = 0; j < server->num_hosted_vms; j++) {
		if (server->hosted_vms[j] == vm) {
			// Shift the remaining VMs one position to the left.
			memmove(&server->hosted_vms[j],
					&server->hosted_vms[j + 1],
					(server->num_hosted_vms - j - 1) * sizeof(VM *));

			server->num_hosted_vms--;
			break;
		}
	}

	free(vm);
}

void reservation_destroy(DataCenter *dc, Reservation *reservation) {
	// Free every VM belonging to the reservation.
	for (size_t i = 0; i < reservation->num_vms; i++) {
		vm_destroy(reservation->vms[i]);
		reservation->vms[i] = NULL;
	}

	reservation->num_vms = 0;

	// Find the reservation inside the Data Center reservation list.
	size_t idx;
	for (idx = 0; idx < dc->num_reservations; idx++) {
			if (&dc->reservations[idx] == reservation)
				break;
	}

	// Reservation not found (should never happen).
	if (idx == dc->num_reservations)
		return;

	// Remove the reservation by shifting the remaining ones.
	memmove(&dc->reservations[idx],
					&dc->reservations[idx + 1],
					(dc->num_reservations - idx - 1) * sizeof(Reservation));

	dc->num_reservations--;
}

static int calculate_cpulimit(double vm_vcpu, size_t local_cores, double cpus_per_server, size_t num_servers){
	double limit = 100 * vm_vcpu * (double)local_cores / (cpus_per_server * (double)num_servers);

	int result = (int)round(limit);

	//Caso o valor arredondado de cpu limit seja < 1 arredonda
	if(result < 1)
		result = 1;

	return result;
}

void spawn_vm_child(const VM *vm, const char *res_id, int cpu_limit) {
	char vm_dir[MAX_PATH_SIZE];

	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST-%s/%s/%s", NUMERO_GRUPO, res_id, vm->id); //Obter o path completo

	//Mudar diretoria
	if (chdir(vm_dir)!=0){
		perror("chdir error");
		_exit(EXIT_FAILURE);
	}

	struct rlimit lim;

	//Configurar os limites de RAM
	lim.rlim_cur = (rlim_t)vm->type->required.ram << 30;
	lim.rlim_max = (rlim_t)vm->type->required.ram << 30;
	if (setrlimit(RLIMIT_AS, &lim) != 0){
		perror("setrlimit error");
		_exit(EXIT_FAILURE);
	}

	//Configurar os limites por Ficheiro
	lim.rlim_cur = (rlim_t)vm->type->required.disk << 30;
	lim.rlim_max = (rlim_t)vm->type->required.disk << 30;
	if (setrlimit(RLIMIT_FSIZE, &lim) != 0){
		perror("setrlimit error");
		_exit(EXIT_FAILURE);
	}

	//Configurar os limites de CPU
	char cpu_str[16];
	snprintf(cpu_str, sizeof(cpu_str), "%d", cpu_limit);

	execlp("cpulimit", "cpulimit", "-q", "-f", "-l", cpu_str, "--", vm->type->exec_path, (char*)NULL);

	perror("execlp error");
	_exit(127);
	}

int spawn_all_vms(DataCenter *dc, Reservation *res, size_t local_cores, double cpus_per_server) {
	for (size_t i = 0; i < res->num_vms; i++) {
		VM *vm = res->vms[i];

		//Copiar os ficheiros de entrada para a diretoria de destino
		if (copy_directory(vm->type->input_folder, res->id, vm->id) != 0){
			fprintf(stderr, "Erro ao copiar diretoria para VM: %s\n", vm->id);
			return -1;
		}

		//Calcular o limite de CPU para a VM
		int cpu_limit = calculate_cpulimit(vm->type->required.cpu, local_cores, cpus_per_server, dc->num_servers);
		
		pid_t pid = fork();

		if(pid < 0) {
			perror("fork error");
			return -1;
		}

		//Filho transforma-se em VM
		if(pid == 0) {
			spawn_vm_child(vm, res->id, cpu_limit);	
		}

		//Pai guarda o pid e marca a VM como em execução
		vm->pid = pid;
		vm->state = VM_STATE_RUNNING;

		pthread_mutex_lock(&dc->mutex);
		//Incrementa a quantidade de VMs ativas
		dc->active_vms++; 
		//Acordar a thread de limpeza
		pthread_cond_signal(&dc->cond);
		pthread_mutex_unlock(&dc->mutex);
	}

	return 0;
}

int destroy_vm_by_pid(DataCenter *dc, pid_t pid){
	for (size_t i = 0; i < dc->num_reservations; i++){
		Reservation *res = &dc->reservations[i];

		for (size_t j = 0; j < res->num_vms; j++){
			if (res->vms[j]->state != VM_STATE_RUNNING || res->vms[j]->pid != pid)
				continue;

			
			vm_destroy(res->vms[j]);
			res->vms[j] = res->vms[--res->num_vms];

			//Se for a última VM apaga a reserva
			if (res->num_vms == 0)
				reservation_destroy(dc, res);

			return 1;
		}
	}
	return 0;
}

void *vm_cleaner_thread(void *arg){
	DataCenter *dc = (DataCenter*)arg;

	while(1){
		pthread_mutex_lock(&dc->mutex);

		//Esperar caso não hajam VMs ativas (ou até ser pedido para terminar)
		while (dc->active_vms == 0 && !dc->shutting_down)
			pthread_cond_wait(&dc->cond, &dc->mutex);

		//Sem VMs ativas e o programa a terminar: sair da thread
		if (dc->active_vms == 0 && dc->shutting_down){
			pthread_mutex_unlock(&dc->mutex);
			break;
		}

		pthread_mutex_unlock(&dc->mutex);

		int status;
		pid_t pid = wait(&status);

		if (pid > 0){ //Caso uma VM tenha terminado
			pthread_rwlock_wrlock(&dc->rw_lock);
			int destroyed = destroy_vm_by_pid(dc, pid);
			pthread_rwlock_unlock(&dc->rw_lock);

			if(destroyed) {
				pthread_mutex_lock(&dc->mutex);
				dc->active_vms--;

				//Avisar o main quando a ultima VM ativa termina
				if (dc->active_vms == 0)
					pthread_cond_signal(&dc->all_done);

				pthread_mutex_unlock(&dc->mutex);
			}
		}
	}
	return NULL;
}

static void print_locked(DataCenter *dc, FILE *stream, const char *msg){
	pthread_mutex_lock(&dc->mutex);
	fprintf(stream, "%s", msg);
	pthread_mutex_unlock(&dc->mutex);
}

void handle_client(DataCenter *dc, Registration *reg){
	int req_rx = open(reg->request_pipe_name, O_RDONLY);
	if (req_rx == -1){
		perror("ERROR: Couldn't open the request pipe");
		return;
	}

	int resp_tx = open(reg->response_pipe_name, O_WRONLY);
	if (resp_tx == -1){
		perror("ERROR: Couldn't open the response pipe");
		close(req_rx);
		return;
	}

	Specs specs = {0};
	specs.result = 0;
	specs.num_servers = dc->num_servers;
	specs.resources.ram = dc->servers[0].total.ram;
	specs.resources.disk = dc->servers[0].total.disk;
	specs.resources.cpu = dc->servers[0].total.cpu;
	
	if (write_all(resp_tx, &specs, sizeof(specs)) <= 0){
		perror("ERROR: Couldn't write on the response pipe");
		close(req_rx);
		close(resp_tx);
		return;
	}

	int session_running = 1;
	char opcode;
	while (session_running && read_all(req_rx, &opcode, sizeof(opcode)) > 0){
		switch (opcode){
			case 2: //disconnect
				session_running = 0;
				break;
			case 3: //define
				//Read the input from the pipe
				VMType input_def;
				if (read_all(req_rx, &input_def, sizeof(input_def)) <= 0){
					perror("ERROR: Couldn't read the request pipe (Operation: 3)");
					session_running = 0;
					break;
				}

				//Define the VM
				char def_result = 0;
				if (datacenter_define_VM(dc, &input_def)){
					def_result = 1;
				}
				
				//Write the result in the response pipe
				if (write_all(resp_tx, &def_result, sizeof(def_result)) == -1){
					perror("ERROR: Couldn't write on the response pipe (Operation: 3)");
					session_running = 0;
					break;
				}
				
				break;
			case 4: //reserve
				Reservation reservation = {0};
				if (read_all(req_rx, &reservation.id, sizeof(reservation.id)) <= 0 ||
					read_all(req_rx, &reservation.items_count, sizeof(reservation.items_count)) <= 0){
					
					perror("ERROR: Couldn't read the request pipe");
					session_running = 0;
					break;
				}

				if (reservation.items_count > MAX_RESERVATIONS_ITEMS){
					session_running = 0;
					break;
				}

				for (size_t i = 0; i < reservation.items_count; i++) {
					ReservationItem *item = &reservation.items[i];

					if (read_all(req_rx, item->vm_type_id, MAX_STRING_SIZE) <= 0 ||
						read_all(req_rx, &item->amount, sizeof(item->amount)) <= 0 ||
						read_all(req_rx, &item->server_id, sizeof(item->server_id)) <= 0) {
						perror("ERROR: Couldn't read the request pipe");
						session_running = 0;
						break;
					}
				}

				if (!session_running){
					break;
				}

				char res_result = 1;
				if (datacenter_reserve(dc, &reservation) == 0){
					res_result = 0;
				}

				if (write_all(resp_tx, &res_result, sizeof(res_result)) == -1){
					perror("ERROR: Couldn't write on the response pipe");
					session_running = 0;
				}

				break;
			case 5: //run
				char res_id[MAX_STRING_SIZE];
				//Read the request pipe
				if(read_all(req_rx, res_id, sizeof(res_id)) <= 0) {
					session_running = 0;
					break;
				}

				char run_result = 1;
				if (datacenter_execute(dc, res_id) == 0) { //Execute the programs
					run_result = 0;
				}
				//Write the result in the response pipe
				if (write_all(resp_tx, &run_result, sizeof(run_result)) == -1){
					session_running = 0;
				}
				break;
			case 6: //list
				PreList pre = {0};

				pthread_rwlock_rdlock(&dc->rw_lock); 

				for (size_t i = 0; i < dc->num_servers; i++) {
					pre.num_vms += dc->servers[i].num_hosted_vms;
				}
				if (write_all(resp_tx, &pre, sizeof(pre)) <= 0) {
					perror("ERROR: Couldn't write on the response pipe");
					session_running = 0;
				}
				for(size_t i = 0 ; session_running && i < dc->num_servers ; i++) {
					Server *server = &dc->servers[i];
					for(size_t j = 0 ; j < server->num_hosted_vms ; j++) {
						VM *vm = &server->hosted_vms[j];
						ListVM vms = {0};
						snprintf(vms.vm_id, sizeof(vms.vm_id), "%s", vm->id);
						snprintf(vms.vm_type_id, sizeof(vms.vm_type_id), "%s", vm->type->id);
						vms.client_id = vm->client_id;
						vms.server_id = vm->server->id;
						vms.vm_state = (char)vm->state;
						
						if (write_all(resp_tx, &vms, sizeof(vms)) <= 0) {
							perror("ERROR: Couldn't write all the response pipe");
							session_running = 0;
							break;
						}
					}
				}
				pthread_rwlock_unlock(&dc->rw_lock);
				break;
		}
	}
	
	close(req_rx);
	close(resp_tx);
}


void *vm_worker_thread(void *arg){
	DataCenter *dc = (DataCenter*)arg;

	while(1){
		/*------GET REGISTRATION DETAILS------*/
		pthread_mutex_lock(&dc->reg_mutex);
		while (dc->reg_count == 0 && !dc->shutting_down){ //In case the datacenter registers are empty
			pthread_cond_wait(&dc->reg_not_empty, &dc->reg_mutex);
		}

		if (dc->shutting_down && dc->reg_count == 0){ //In case the datacenter is turning off and there are no register requests
			pthread_mutex_unlock(&dc->reg_mutex); 
			break;
		}

		//Registration reg = dc->cp_buffer[dc->reg_head]; //Get the Registration
		dc->reg_head = (dc->reg_head + 1) % dc->reg_capacity;
		dc->reg_count--;

		pthread_cond_signal(&dc->reg_not_full); //Signal that there is a free space in the buffer
		pthread_mutex_unlock(&dc->reg_mutex);

		int fd = 0;
		//Execução dos comandos
		int file_finished = 0;
		while(!file_finished){
			switch (get_next_command(fd)){ //Getting the command line from the file
				case CMD_DEFINE: {
					VMType vmtype;

					if (parse_define(fd, &vmtype) != 0) {
						print_locked(dc, stderr, "Invalid define command. See H (help) for usage.\n");
						continue;
					}
					
					//Definir as VMs no datacenter 
					if(datacenter_define_VM(dc, &vmtype) != 0){
						print_locked(dc, stderr, "Failed to define VM.\n");
						continue;
					}
					print_locked(dc, stdout, "VM successfully defined!\n");

					break;
				}

				case CMD_RESERVE: {
					Reservation reservation = {0};

					size_t num_items = parse_reserve(fd, &reservation, MAX_RESERVATIONS_ITEMS);

					if (num_items == 0) {
						print_locked(dc, stderr, "Invalid reserve command. See H (help) for usage.\n");
						continue;
					}

					if (datacenter_reserve(dc, &reservation) != 0) {
						print_locked(dc, stderr, "Failed to reserve VMs.\n");
						continue;
					}

					print_locked(dc, stdout, "Reservation made successfully!\n");

					break;
				}

				case CMD_EXECUTE:
					char id[MAX_STRING_SIZE];

					if(parse_execute(fd, id) != 0){
						print_locked(dc, stderr, "Invalid execute command. See H (help) for usage.\n");
						continue;
					}

					if (datacenter_execute(dc, id) != 0) {
						print_locked(dc, stderr, "Failed to execute reservation.\n");
						continue;
					}

					print_locked(dc, stdout, "Finished reservation execution!\n");

					break;

				case CMD_LIST:
					if (datacenter_list(dc) != 0) {
						print_locked(dc, stderr, "Failed to list VMs.\n");
						continue;
					}

					break;

				case CMD_WAIT:
					unsigned int delay;

					if(parse_wait(fd, &delay) != 0){
						print_locked(dc, stderr, "Invalid wait command. See H (help) for usage.\n");
						continue;
					}

					datacenter_wait(delay);
					break;

				case CMD_INVALID:
					print_locked(dc, stderr, "Invalid Command. See H (help) for usage.\n");
					break;

				case CMD_HELP:
					print_locked(dc, stdout,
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
	}
	return NULL;
}


const char *vm_state_to_string(VMState state) {
    switch (state) {
        case VM_STATE_RESERVED:   return "RESERVED";
        case VM_STATE_RUNNING:    return "RUNNING";
        case VM_STATE_TERMINATED: return "TERMINATED";
        default:                  return "UNKNOWN";
    }
}

const char *res_state_to_string(ReservationState state) {
    switch (state) {
			case RES_STATE_PENDING:  return "PENDING";
			case RES_STATE_RUNNING:  return "RUNNING";
			case RES_STATE_FINISHED: return "FINISHED";
			default:                 return "UNKNOWN";
    }
}