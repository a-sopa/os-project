#include "datacenter.h"
#include "datacenter_utils.h"

#include <stdio.h>
#include <time.h>
#include <stdlib.h>
#include <string.h>
#include <pthread.h>

// Initializes the counters, locks and condition variables (before any thread exists)
void datacenter_init(DataCenter *dc) {
	dc->servers = NULL;
	dc->num_servers = 0;

	dc->num_vm_types = 0;

	dc->num_reservations = 0;

	dc->configured = 0;

	dc->active_vms = 0;

	if (pthread_rwlock_init(&dc->rw_lock, NULL) != 0){
		perror("Erro ao inicializar rw_lock");
		return;
	}

	if (pthread_mutex_init(&dc->mutex, NULL) != 0){
		perror("Erro ao inicializar mutex");
		pthread_rwlock_destroy(&dc->rw_lock);
		return;
	}

	if (pthread_cond_init(&dc->cond, NULL) != 0){
		perror("Erro ao inicializar variável de condicao");
		pthread_rwlock_destroy(&dc->rw_lock);
		pthread_mutex_destroy(&dc->mutex);
		return;
	}

	if (pthread_cond_init(&dc->all_done, NULL) != 0){
		perror("Erro ao inicializar variável de condicao");
		pthread_rwlock_destroy(&dc->rw_lock);
		pthread_mutex_destroy(&dc->mutex);
		pthread_cond_destroy(&dc->cond);
		return;
	}

	if (pthread_mutex_init(&dc->reg_mutex, NULL) != 0){
		perror("Erro ao inicializar mutex de registo");
		pthread_rwlock_destroy(&dc->rw_lock);
		pthread_mutex_destroy(&dc->mutex);
		pthread_mutex_destroy(&dc->reg_mutex);
		pthread_cond_destroy(&dc->cond);
		return;
	}

	if (pthread_cond_init(&dc->reg_not_empty, NULL) != 0){
		perror("Erro ao inicializar variável de condição de registo");
		pthread_rwlock_destroy(&dc->rw_lock);
		pthread_mutex_destroy(&dc->mutex);
		pthread_mutex_destroy(&dc->reg_mutex);
		pthread_cond_destroy(&dc->cond);
		pthread_cond_destroy(&dc->reg_not_empty);
	}

	if (pthread_cond_init(&dc->reg_not_full, NULL) != 0){
		perror("Erro ao inicializar variável de condição de registo");
		pthread_rwlock_destroy(&dc->rw_lock);
		pthread_mutex_destroy(&dc->mutex);
		pthread_mutex_destroy(&dc->reg_mutex);
		pthread_cond_destroy(&dc->cond);
		pthread_cond_destroy(&dc->reg_not_empty);
		pthread_cond_destroy(&dc->reg_not_full);
	}
	// Empty circular buffer
	dc->reg_head = 0;
	dc->reg_tail = 0;
	dc->reg_count = 0;

	dc->shutting_down = 0;
}

// Frees the VMs, the servers and the buffer, and destroys the locks
void datacenter_destroy(DataCenter *dc) {
	for (size_t i = 0; i < dc->num_servers; i++) {
		for(size_t j = 0; j < dc->servers[i].num_hosted_vms; j++){
			free(dc->servers[i].hosted_vms[j]);
		}
	}
	free(dc->servers);
	free(dc->cp_buffer);

	pthread_rwlock_destroy(&dc->rw_lock);
	pthread_mutex_destroy(&dc->mutex);
	pthread_mutex_destroy(&dc->reg_mutex);
	pthread_cond_destroy(&dc->reg_not_empty);
	pthread_cond_destroy(&dc->reg_not_full);
	pthread_cond_destroy(&dc->cond);
	pthread_cond_destroy(&dc->all_done);
}

// Creates num_servers servers with the same resources and a buffer with max_clients slots (no lock: no threads yet)
int datacenter_configure(DataCenter *dc, size_t num_servers, Resources *resources, size_t max_clients){
	if(dc->configured){
		fprintf(stderr, "Data Center is already configured!\n");
		return 1;
	}

	if (num_servers == 0 || resources->ram == 0 || resources->disk == 0 || resources->cpu <= 0.0 || max_clients == 0) {
		fprintf(stderr, "Invalid configuration values.\n");
		return 1;
	}

	dc->servers = (Server*)malloc(num_servers*sizeof(Server));

	if(dc->servers == NULL){
		fprintf(stderr, "Failed to allocate memory for servers.\n");
		return 1;
	}

	for (size_t i = 0; i < num_servers; i++) {
		dc->servers[i].id = i+1; //Server ids start at 1
		dc->servers[i].total = *resources;
		dc->servers[i].available = *resources;
		dc->servers[i].num_hosted_vms = 0;
	}

	dc->max_threads = max_clients;
	dc->num_servers = num_servers;

	dc->cp_buffer = malloc(sizeof(Registration) * max_clients);
	if (dc->cp_buffer == NULL){
		perror("Failed to allocate memory for servers.\n");
		return 1;
	}
	
	dc->reg_capacity = max_clients;

	dc->configured = 1;

	return 0;
}

// Command D: validates the VM type and stores it with absolute paths (write lock: changes vm_types)
int datacenter_define_VM(DataCenter *dc, VMType *type){
	pthread_rwlock_wrlock(&dc->rw_lock);

	if (!dc->configured) {
		fprintf(stderr, "Data Center needs to be configured!\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if(VMType_exists(dc, type->id) != NULL){ //Ids must be unique
		fprintf(stderr, "VM type with id %s already exists.\n", type->id);
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if (!file_exists(type->exec_path)) {
		fprintf(stderr, "Invalid executable path.\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if (!path_exists(type->input_folder)) {
		fprintf(stderr, "Invalid input folder.\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	// Absolute paths, because the VM runs after chdir() to its own folder
	if (absolute_path(type->exec_path, type->exec_path, MAX_PATH_SIZE) != 0 ||
			absolute_path(type->input_folder, type->input_folder, MAX_PATH_SIZE) != 0) {
		fprintf(stderr, "Invalid path.\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if(dc->num_vm_types >= MAX_VM_TYPES){
		fprintf(stderr, "Maximum of VM types reached.\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}
	
	dc->vm_types[dc->num_vm_types++] = *type;

	pthread_rwlock_unlock(&dc->rw_lock);
	return 0;
}

// Command R: checks that every VM fits, then takes the resources (all or nothing, under the write lock)
int datacenter_reserve(DataCenter *dc, Reservation *reservation) {
	pthread_rwlock_wrlock(&dc->rw_lock);

	if (!dc->configured) {
		fprintf(stderr, "Data Center needs to be configured!\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if(reservation_validate(dc, reservation) != 0){ //Simulates the reservation on a copy of the resources
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if (dc->num_reservations >= MAX_RESERVATIONS){
		fprintf(stderr, "Max number of reservations reached\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if (reservation_commit(dc, reservation) != 0){ //Creates the VMs and takes the resources from the servers
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	dc->reservations[dc->num_reservations] = *reservation;
	dc->num_reservations++;

	pthread_rwlock_unlock(&dc->rw_lock);
	return 0;
}

// Called when a client leaves: deletes its PENDING reservations (RUNNING ones keep going)
void datacenter_remove_pending(DataCenter *dc, int client_id) {
	pthread_rwlock_wrlock(&dc->rw_lock);

	// Backwards, because reservation_destroy shifts the array
	for (size_t i = dc->num_reservations; i > 0; i--) {
		Reservation *res = &dc->reservations[i - 1];

		if (res->client_id == client_id && res->state == RES_STATE_PENDING)
			reservation_destroy(dc, res);
	}

	pthread_rwlock_unlock(&dc->rw_lock);
}

// Command A: starts every VM of a PENDING reservation and marks it RUNNING
int datacenter_execute(DataCenter *dc, const char *reservation_id) {
	pthread_rwlock_wrlock(&dc->rw_lock);

	if(!dc->configured){
		fprintf(stderr, "Data Center needs to be configured!\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}
	
	Reservation *res = find_pending_reservation(dc, reservation_id); //NULL if it does not exist or already ran
	if (!res){
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	if (spawn_all_vms(dc, res) != 0){ //Copies the input folders and forks one process per VM
		pthread_rwlock_unlock(&dc->rw_lock);	
		return 1;
	}

	res->state = RES_STATE_RUNNING;

	pthread_rwlock_unlock(&dc->rw_lock);
	return 0;
}

int datacenter_list(DataCenter *dc) {
	pthread_rwlock_rdlock(&dc->rw_lock);

	if (!dc->configured) {
		fprintf(stderr, "Data Center needs to be configured!\n");
		pthread_rwlock_unlock(&dc->rw_lock);
		return 1;
	}

	//Lock ao mutex para evitar escritas simultaneas no stdout
	pthread_mutex_lock(&dc->mutex);

	printf("=================================== DATA CENTER STATUS ===================================\n");
	printf("\n[ PHYSICAL SERVERS ] (%zu total)\n", dc->num_servers);
	printf("------------------------------------------------------------------------------------------\n");

	for (size_t i = 0; i < dc->num_servers; i++) {
		Server server = dc->servers[i];

		Resources used = server.total;
		resources_sub(&used, server.available);

		printf(" Server #%zu\n", server.id);
		printf("   ├─ Resources Total     : %6.2f vCPUs | %3zu GB RAM | %3zu GB Disk\n",
						server.total.cpu, server.total.ram, server.total.disk);
		printf("   ├─ Resources Used      : %6.2f vCPUs | %3zu GB RAM | %3zu GB Disk\n",
						used.cpu, used.ram, used.disk);
		printf("   ├─ Resources Available : %6.2f vCPUs | %3zu GB RAM | %3zu GB Disk\n",
						server.available.cpu, server.available.ram, server.available.disk);
		printf("   └─ Hosted VMs (%zu):\n", server.num_hosted_vms);

		if (server.num_hosted_vms == 0) {
			printf("        (None)\n");
		} else {
			for (size_t j = 0; j < server.num_hosted_vms; j++) {
				VM *vm = server.hosted_vms[j];
				const char *prefix = (j == server.num_hosted_vms - 1) ? "└──" : "├──";

				printf("        %s VM ID : %-16s | Type: %-10s | State: %-10s",
								prefix,
								vm->id,
								vm->type ? vm->type->id : "Unknown",
								vm_state_to_string(vm->state));

				if (vm->state == VM_STATE_RUNNING) {
					printf(" | PID: %d", (int)vm->pid);
				}
				printf("\n");
			}
		}
		printf("\n");
	}

	printf("[ DEFINED VM TYPES ] (%zu registered)\n", dc->num_vm_types);
	printf("------------------------------------------------------------------------------------------\n");
	if (dc->num_vm_types == 0) {
		printf(" (None)\n\n");
	} else {
			for (size_t i = 0; i < dc->num_vm_types; i++) {
				VMType vt = dc->vm_types[i];
				printf("  * Type ID: %-12s | Requirements: %.2f vCPU, %zu GB RAM, %zu GB Disk\n",
								vt.id, vt.required.cpu, vt.required.ram, vt.required.disk);
				printf("    ├─ Executable : %s\n", vt.exec_path);
				printf("    └─ Input Dir  : %s\n\n", vt.input_folder);
			}
			printf("\n");
	}

	printf("[ RESERVATIONS ] (%zu total)\n", dc->num_reservations);
	printf("------------------------------------------------------------------------------------------\n");
	if (dc->num_reservations == 0) {
		printf(" (None)\n\n");
	} else {
		for (size_t i = 0; i < dc->num_reservations; i++) {
			Reservation res = dc->reservations[i];
			printf("  * Reservation ID: %-12s | State: %-8s | Total VMs: %zu\n",
							res.id, res_state_to_string(res.state), res.num_vms);

			printf("    ├─ Requested Pairs:\n");
			for (size_t k = 0; k < res.items_count; k++) {
				printf("    │    • %-12s : %zu unit(s)\n", res.items[k].vm_type_id, res.items[k].amount);
			}

			printf("    └─ Allocated VMs:\n");
			if (res.num_vms == 0) {
				printf("         (None)\n");
			} else {
					for (size_t k = 0; k < res.num_vms; k++) {
						VM *vm = res.vms[k];
						const char *prefix = (k == res.num_vms - 1) ? "└──" : "├──";
						printf("         %s ID: %-15s | Host Server: #%zu\n",
										prefix,
										vm->id,
										vm->server->id);
					}
			}
			printf("\n");
		}
	}

	printf("================================================================--------------------------\n\n");
	
	pthread_mutex_unlock(&dc->mutex);
	pthread_rwlock_unlock(&dc->rw_lock);
	return 0;
}

void datacenter_wait(unsigned int delay_ms){
	struct timespec delay = (struct timespec){delay_ms / 1000, (delay_ms % 1000) * 1000000};
	nanosleep(&delay, NULL);
}