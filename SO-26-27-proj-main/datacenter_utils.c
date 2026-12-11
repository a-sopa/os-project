#include "datacenter.h"
#include "datacenter_utils.h"
#include "constants.h"
#include "parser.h"
#include "common.h"
#include "api.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <math.h>
#include <pthread.h>
#include <sys/wait.h>
#include <sys/resource.h>
#include <signal.h>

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

			new_vm->client_id = reservation->client_id;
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

// static int calculate_cpulimit(double vm_vcpu, size_t local_cores, double cpus_per_server, size_t num_servers){
// 	double limit = 100 * vm_vcpu * (double)local_cores / (cpus_per_server * (double)num_servers);

// 	int result = (int)round(limit);

// 	//Caso o valor arredondado de cpu limit seja < 1 arredonda
// 	if(result < 1)
// 		result = 1;

// 	return result;
// }

// Returns 1 if some RUNNING VM still has this pid (it was not reaped by the cleaner yet)
static int vm_is_running(DataCenter *dc, pid_t pid){
	for (size_t i = 0; i < dc->num_reservations; i++){
		Reservation *res = &dc->reservations[i];
		for (size_t j = 0; j < res->num_vms; j++){
			if (res->vms[j]->state == VM_STATE_RUNNING && res->vms[j]->pid == pid)
				return 1;
		}
	}
	return 0;
}

// Sends the signal to the VMs of the execution that are still running; returns how many got it
static int signal_running_vms(TimeoutInfo *arg, int signal){
	int killed = 0;
	pthread_rwlock_rdlock(&arg->dc->rw_lock); //Read lock: the cleaner cannot destroy VMs meanwhile
	for (size_t i = 0; i < arg->num_pids; i++){
		if (vm_is_running(arg->dc, arg->pids[i])){ //Never signal a pid that already finished
			kill(arg->pids[i], signal);
			killed++;
		}
	}
	pthread_rwlock_unlock(&arg->dc->rw_lock);
	return killed;
}

// One thread per execution: after the timeout sends SIGTERM, 2 s later SIGKILL, and warns the client with SIGUSR1
void *vm_timeout_thread(void *arg){
	TimeoutInfo *a = (TimeoutInfo*)arg;

	sleep(a->timeout);
	if (signal_running_vms(a, SIGTERM) > 0){ //Only if some VM was still running
		sleep(2); //Time for the VMs to finish cleanly
		signal_running_vms(a, SIGKILL);  //SIGKILL cannot be caught or ignored
		kill(a->client_pid, SIGUSR1); //Tell the client its VMs were stopped
	}
	free(a); //Allocated by spawn_all_vms
	return NULL;
}

// Child after fork(): goes to the VM folder, sets RAM/disk limits and becomes the VM program (never returns)
void spawn_vm_child(const VM *vm, const char *res_id) {
	char vm_dir[MAX_PATH_SIZE];

	snprintf(vm_dir, sizeof(vm_dir), "/tmp/CloudIST-%s/%s/%s", NUMERO_GRUPO, res_id, vm->id); //Obtain absolute path

	//Change directory
	if (chdir(vm_dir)!=0){
		perror("chdir error");
		_exit(EXIT_FAILURE);
	}

	struct rlimit lim;

	// RAM limit (GB -> bytes: << 30 is * 2^30)
	lim.rlim_cur = (rlim_t)vm->type->required.ram << 30;
	lim.rlim_max = (rlim_t)vm->type->required.ram << 30;
	if (setrlimit(RLIMIT_AS, &lim) != 0){
		perror("setrlimit error");
		_exit(EXIT_FAILURE);
	}

	// Maximum size of each file the VM writes (GB -> bytes)
	lim.rlim_cur = (rlim_t)vm->type->required.disk << 30;
	lim.rlim_max = (rlim_t)vm->type->required.disk << 30;
	if (setrlimit(RLIMIT_FSIZE, &lim) != 0){
		perror("setrlimit error");
		_exit(EXIT_FAILURE);
	}

	execl(vm->type->exec_path, vm->type->exec_path, (char*)NULL); //Only returns on error

	perror("execl error");
	_exit(127); //_exit: the child must not flush or run the parent's cleanup
}

// Command A: copies the input folder and forks one process per VM, then starts the timeout thread
int spawn_all_vms(DataCenter *dc, Reservation *res) {
	TimeoutInfo *info = malloc(sizeof(TimeoutInfo)); //Freed by the timeout thread
	if(info == NULL) {
		return -1;
	}
	for (size_t i = 0; i < res->num_vms; i++) {
		VM *vm = res->vms[i];

		//Copiar os ficheiros de entrada para a diretoria de destino
		if (copy_directory(vm->type->input_folder, res->id, vm->id) != 0){
			fprintf(stderr, "Erro ao copiar diretoria para VM: %s\n", vm->id);
			free(info);
			return -1;
		}

		pid_t pid = fork();

		if(pid < 0) {
			perror("fork error");
			free(info);
			return -1;
		}

		//Child: becomes the VM
		if(pid == 0) {
			spawn_vm_child(vm, res->id);	
		}

		// Parent: saves the pid and marks the VM as running
		vm->pid = pid;
		vm->state = VM_STATE_RUNNING;

		info->pids[i] = pid;

		pthread_mutex_lock(&dc->mutex);
		dc->active_vms++; 
		//Wake the cleaner thread		
		pthread_cond_signal(&dc->cond);
		pthread_mutex_unlock(&dc->mutex);
	}
	info->dc = dc;
	info->num_pids = res->num_vms;
	info->timeout = res->timeout;
	info->client_pid = res->client_pid;


	pthread_t timeout_thread;
	if(pthread_create(&timeout_thread, NULL, vm_timeout_thread, info) != 0) {
		free(info);
		return -1;
	};
	pthread_detach(timeout_thread); //Nobody joins it: its memory is freed when it ends
	return 0;
}

// Destroys the RUNNING VM with this pid and the reservation if it was its last VM (needs the write lock)
int destroy_vm_by_pid(DataCenter *dc, pid_t pid){
	for (size_t i = 0; i < dc->num_reservations; i++){
		Reservation *res = &dc->reservations[i];

		for (size_t j = 0; j < res->num_vms; j++){
			if (res->vms[j]->state != VM_STATE_RUNNING || res->vms[j]->pid != pid)
				continue;

			vm_destroy(res->vms[j]);
			res->vms[j] = res->vms[--res->num_vms]; //Last VM takes its place in the array

			if (res->num_vms == 0) //Last VM of the reservation: delete the reservation
				reservation_destroy(dc, res);

			return 1;
		}
	}
	return 0;
}

// Waits for VMs to finish (wait) and frees their resources; sleeps while no VM is running
void *vm_cleaner_thread(void *arg){
	DataCenter *dc = (DataCenter*)arg;

	while(1){
		pthread_mutex_lock(&dc->mutex);

		// Sleep while there are no running VMs (wait() would fail right away)
		while (dc->active_vms == 0 && !dc->shutting_down)
			pthread_cond_wait(&dc->cond, &dc->mutex);

		//Without active VMs and the program shutting down: leaves the thread
		if (dc->active_vms == 0 && dc->shutting_down){
			pthread_mutex_unlock(&dc->mutex);
			break;
		}

		pthread_mutex_unlock(&dc->mutex);

		int status;
		pid_t pid = wait(&status); //Blocks until any VM ends (no lock held while waiting)

		if (pid > 0){ //In case a VM has ended
			pthread_rwlock_wrlock(&dc->rw_lock);
			int destroyed = destroy_vm_by_pid(dc, pid);
			pthread_rwlock_unlock(&dc->rw_lock);

			if(destroyed) {
				pthread_mutex_lock(&dc->mutex);
				dc->active_vms--;

				//Warns main when the last active VM ends
				if (dc->active_vms == 0)
					pthread_cond_signal(&dc->all_done);

				pthread_mutex_unlock(&dc->mutex);
			}
		}
	}
	return NULL;
}

// Serves one client: opens its pipes, sends the specs and answers D/R/A/L until it disconnects
void handle_client(DataCenter *dc, Registration *reg){
	// Same order as the client (request first) so neither side blocks forever in open()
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

	// Answer to connect: number of servers and resources of each one
	Specs specs = {0};
	specs.result = 0;
	specs.num_servers = dc->num_servers;
	specs.resources.ram = dc->servers[0].total.ram;
	specs.resources.disk = dc->servers[0].total.disk;
	specs.resources.cpu = dc->servers[0].total.cpu;
	
	if (write_all(resp_tx, &specs, sizeof(specs)) <= 0){
		close(req_rx);
		close(resp_tx);
		return;
	}

	int session_running = 1;
	int has_reservation = 0; //Only one successful reservation per session
	char opcode;

	// read_all <= 0: the client closed the pipe (or error), so the session ends
	while (session_running && read_all(req_rx, &opcode, sizeof(opcode)) > 0){
		switch (opcode){
			case DISCONNECT:
				session_running = 0;
				break;

			case DEFINE:
				// Request: the whole VMType struct
				VMType input_def;
				if (read_all(req_rx, &input_def, sizeof(input_def)) <= 0){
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
					session_running = 0;
					break;
				}
				
				break;

			case RESERVE:
				// Request: id | items_count | timeout | items_count x (type, amount, server)
				Reservation reservation = {0};
				if (read_all(req_rx, &reservation.id, sizeof(reservation.id)) <= 0 ||
					read_all(req_rx, &reservation.items_count, sizeof(reservation.items_count)) <= 0 ||
					read_all(req_rx, &reservation.timeout, sizeof(reservation.timeout)) <= 0){
					
					session_running = 0;
					break;
				}

				if (reservation.items_count > MAX_RESERVATIONS_ITEMS){ //Would overflow the items array
					session_running = 0;
					break;
				}

				reservation.client_id = (int)reg->client_id; //Owner, to delete its PENDING reservations later
				reservation.client_pid = reg->client_pid; //Who gets SIGUSR1 on timeout


				for (size_t i = 0; i < reservation.items_count; i++) {
					ReservationItem *item = &reservation.items[i];

					if (read_all(req_rx, item->vm_type_id, MAX_STRING_SIZE) <= 0 ||
						read_all(req_rx, &item->amount, sizeof(item->amount)) <= 0 ||
						read_all(req_rx, &item->server_id, sizeof(item->server_id)) <= 0) {

						session_running = 0;
						break;
					}
				}

				if (!session_running){
					break;
				}

				char res_result = 1;
				if (!has_reservation && datacenter_reserve(dc, &reservation) == 0){
					res_result = 0;
					has_reservation = 1;
				}

				if (write_all(resp_tx, &res_result, sizeof(res_result)) == -1){
					session_running = 0;
				}

				break;

			case EXE:
				// Requests reservation ID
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

			case LIST:
				// Answer: number of VMs, then one ListVM per VM
				PreList pre = {0};

				pthread_rwlock_rdlock(&dc->rw_lock); //Read lock: the VMs cannot change while they are sent

				for (size_t i = 0; i < dc->num_servers; i++) {
					pre.num_vms += dc->servers[i].num_hosted_vms;
				}
				if (write_all(resp_tx, &pre, sizeof(pre)) <= 0) {
					session_running = 0;
				}
				for(size_t i = 0 ; session_running && i < dc->num_servers ; i++) {
					Server *server = &dc->servers[i];
					for(size_t j = 0 ; j < server->num_hosted_vms ; j++) {
						VM *vm = server->hosted_vms[j];
						ListVM vms = {0};
						snprintf(vms.vm_id, sizeof(vms.vm_id), "%s", vm->id);
						snprintf(vms.vm_type_id, sizeof(vms.vm_type_id), "%s", vm->type->id);
						vms.client_id = vm->client_id;
						vms.server_id = vm->server->id;
						vms.vm_state = (char)vm->state;
						
						if (write_all(resp_tx, &vms, sizeof(vms)) <= 0) {
							session_running = 0;
							break;
						}
					}
				}
				pthread_rwlock_unlock(&dc->rw_lock);
				break;
		}
	}
	// Client left: free its reservations that never ran
	datacenter_remove_pending(dc, (int)reg->client_id);
	close(req_rx);
	close(resp_tx);
}

// Consumer: takes one registration from the buffer and serves that client, forever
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

		Registration reg = dc->cp_buffer[dc->reg_head]; //Get the Registration
		dc->reg_head = (dc->reg_head + 1) % dc->reg_capacity;
		dc->reg_count--;

		pthread_cond_signal(&dc->reg_not_full); //Signal that there is a free space in the buffer
		pthread_mutex_unlock(&dc->reg_mutex);

		handle_client(dc, &reg); 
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