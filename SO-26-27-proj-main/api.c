#include <fcntl.h>
#include <stdio.h>
#include <string.h>
#include <sys/stat.h>
#include <stdlib.h>
#include <unistd.h>
#include <stdint.h>
#include <time.h>

#include "api.h"
#include "parser.h"
#include "filesystem.h"
#include "datacenter.h"
#include "common.h"

static int req_tx = -1;
static int resp_rx = -1;
static char request_pipe_path[MAX_PIPE_PATH_LENGTH];
static char response_pipe_path[MAX_PIPE_PATH_LENGTH];

void pretty_print_cloud_specs(size_t num_servers, size_t ram, size_t disk, double cpus) {
	printf("╔══════════════════════════════════════════╗\n");
	printf("║         CloudIST - Connected!            ║\n");
	printf("╠══════════════════════════════════════════╣\n");
	printf("║                                          ║\n");
	printf("║  Servers       : %-24zu║\n", num_servers);
	printf("║  RAM / Server  : %-24zu║\n", ram);
	printf("║  Disk / Server : %-24zu║\n", disk);
	printf("║  CPUs / Server : %-24.2f║\n", cpus);
	printf("║                                          ║\n");
	printf("╚══════════════════════════════════════════╝\n");
	printf("\n");
}

char *convert_vm_state_to_string(VMState state) {
	switch (state) {
		case VM_STATE_RESERVED:   return "RESERVED";
		case VM_STATE_RUNNING:    return "RUNNING";
		case VM_STATE_TERMINATED: return "TERMINATED";
		default:                  return "UNKNOWN";
	}
}

void print_vm(char * vm_id, char * vm_type_id, size_t server_id, char vm_state) {
	printf("VM ID : %s | VM Type: %s | Server ID: %zu | State: %s\n",
				vm_id,
				vm_type_id,
				server_id,
				convert_vm_state_to_string((VMState) vm_state));
}

int cloudIst_connect(char const* req_pipe_path, char const* resp_pipe_path, char const* server_pipe_path, unsigned int client_id) {
	/*--------CREATING FIFOS--------*/
	// Remove FIFOs left by a previous run with the same names (otherwise mkfifo fails)
	unlink(req_pipe_path);
	unlink(resp_pipe_path);

	if (mkfifo(req_pipe_path, MKFIFO_PERMISSION) == -1 || mkfifo(resp_pipe_path, MKFIFO_PERMISSION) == -1){
		perror("Error: Couldn't create request/response fifos");
		return EXIT_FAILURE;
	}
	
	/*--------OPEN REGISTER FIFO--------*/
	int server_rx = open(server_pipe_path, O_WRONLY);
	if (server_rx == -1){
		perror("Error: Open registration fifo");
		return EXIT_FAILURE;
	}

	//Fill the registration parameters
	Registration registration = {0}; //Zeroed, so no garbage bytes are sent
	registration.opcode = 1;
	snprintf(registration.request_pipe_name, sizeof(registration.request_pipe_name), "%s", req_pipe_path);
	snprintf(registration.response_pipe_name, sizeof(registration.response_pipe_name), "%s", resp_pipe_path);
	registration.client_id = client_id;
	registration.client_pid = getpid(); //The server sends SIGUSR1 to this pid on timeout

	//Fill the static attributes
	snprintf(request_pipe_path, sizeof(request_pipe_path), "%s", req_pipe_path);
	snprintf(response_pipe_path, sizeof(response_pipe_path), "%s", resp_pipe_path);
	
	//Write the registration parameters in registration fifo
	if (write_all(server_rx, &registration, sizeof(registration)) == -1){
		return EXIT_FAILURE;
	}
	close(server_rx);

	/*--------OPEN CLIENT FIFOS--------*/
	// Blocks until a worker thread takes our registration and opens the other end
	req_tx = open(req_pipe_path, O_WRONLY); //Open the request pipe to write the request
	if (req_tx == -1){
		perror("ERROR: Couldn't open request pipe to write");
		return EXIT_FAILURE;
	}

	resp_rx = open(resp_pipe_path, O_RDONLY); //Open the response pipe to read the response
	if (resp_rx == -1){
		perror("ERROR: Couldn't open the response pipe to read");
		return EXIT_FAILURE;
	}

	/*--------READ RESPONSE FIFOS--------*/
	// The server answers with the number of servers and the resources of each one
	Specs specs;
	if (read_all(resp_rx, &specs, sizeof(specs)) <= 0){
		return EXIT_FAILURE;
	}

	//Fill the attributes
	size_t num_servers = specs.num_servers;
	size_t ram = specs.resources.ram;
	size_t disk = specs.resources.disk;
	double cpus = specs.resources.cpu;

	//printf("%ld %ld %ld %2.f\n", num_servers, ram, disk, cpus); //TESTE

	//Print server's specifications to stdout
	pretty_print_cloud_specs(num_servers, ram, disk, cpus);
	return 0;
}

// Tells the server we are leaving, then closes and deletes our FIFOs
int cloudIst_disconnect(){
	char opcode = 2;

	if (write_all(req_tx, &opcode, sizeof(opcode)) == -1){
		return EXIT_FAILURE;
	}

	close(req_tx);
	close(resp_rx);

	unlink(request_pipe_path);
	unlink(response_pipe_path);
	
	return 0;
}

// Request: opcode | VMType struct. Response: 1 char (0 = success)
int cloudIst_define(VMType vm_type) {
	char opcode = 3;

	if (write_all(req_tx, &opcode, sizeof(opcode)) == -1){ //Write the opcode in the request fifo
		return EXIT_FAILURE;
	} 

	if (write_all(req_tx, &vm_type, sizeof(vm_type)) == -1){ //Write the remaining of the arguments
		return EXIT_FAILURE;
	} 

	char result;
	if (read_all(resp_rx, &result, sizeof(result)) <= 0){ //0: the server closed the pipe
		return 1;
	}

	if (result == 0){
		return 0;
	}

	return 1;
}

// Request: opcode | id | items_count | timeout | items_count x (type, amount, server). Response: 1 char
int cloudIst_reserve(Reservation reservation) {
	char opcode = 4;
	if (write_all(req_tx, &opcode, sizeof(opcode)) == -1 ||
		write_all(req_tx, reservation.id, MAX_STRING_SIZE) == -1 ||
		write_all(req_tx, &reservation.items_count, sizeof(reservation.items_count)) == -1 ||
		write_all(req_tx, &reservation.timeout, sizeof(reservation.timeout)) == -1 ) {
		return EXIT_FAILURE;
	}

	for (size_t i = 0; i < reservation.items_count; i++) {
		ReservationItem *item = &reservation.items[i];

		if (write_all(req_tx, item->vm_type_id, MAX_STRING_SIZE) == -1 ||
			write_all(req_tx, &item->amount, sizeof(item->amount)) == -1 ||
			write_all(req_tx, &item->server_id, sizeof(item->server_id)) == -1) {
			return EXIT_FAILURE;
		}
	}

	char result;
	if (read_all(resp_rx, &result, sizeof(result)) <= 0) {
		return 1;
	}

	if (result == 0) {
		return 0;
	}
	
	return 1;
}

// Request: opcode | reservation id (fixed size). Response: 1 char
int cloudIst_run(char *reservation_id) {
	char opcode = 5;

	char id[MAX_STRING_SIZE] = {0};
	snprintf(id, sizeof(id), "%s", reservation_id);

	if (write_all(req_tx, &opcode, sizeof(opcode)) == -1) {
		return EXIT_FAILURE;
	}

	if (write_all(req_tx, &id, sizeof(id)) == -1) {
		return EXIT_FAILURE;
	}
	char result;
	if (read_all(resp_rx, &result, sizeof(result)) <= 0) {
		return 1;
	}

	if (result == 0) {
		return 0;
	}
	
	return 1;
}

// Request: opcode. Response: PreList (number of VMs), then one ListVM per VM
int cloudIst_list_vms() {
	char opcode = 6;

	if (write_all(req_tx, &opcode, sizeof(opcode)) == -1){
		return EXIT_FAILURE;
	}

	PreList pre;

	if (read_all(resp_rx, &pre, sizeof(pre)) <= 0){
		return EXIT_FAILURE;
	}

	if (pre.result != 0){
		return 1;
	}

	ListVM vm_to_list;
	// Reads exactly the number of VMs announced in PreList
	for (size_t i = 0; i < pre.num_vms; i++){
		if (read_all(resp_rx, &vm_to_list, sizeof(vm_to_list)) <= 0){
			return EXIT_FAILURE;
		}
		print_vm(vm_to_list.vm_id, vm_to_list.vm_type_id, vm_to_list.server_id, vm_to_list.vm_state);
	}

	return 0;
}


int send_command(ParsedCommand *cmd) {

	switch (cmd->type) {
		case CMD_DEFINE:
			if (cloudIst_define(cmd->data.vmtype)) {
				fprintf(stderr, "Error defining VM type %s\n", cmd->data.vmtype.id);
			} else {
				fprintf(stdout, "Defined VM %s\n", cmd->data.vmtype.id);
			}
			break;

		case CMD_RESERVE:
			if (cloudIst_reserve(cmd->data.reservation)) {
				fprintf(stderr, "Error making reservation %s\n", cmd->data.reservation.id);
			} else {
				fprintf(stdout, "Reserved %s\n", cmd->data.reservation.id);
			}
			break;

		case CMD_EXECUTE:
			if (cloudIst_run(cmd->data.id)) {
				fprintf(stderr, "Failed to execute reservation %s.\n", cmd->data.id);
			} else {
				printf("Running reservation %s\n", cmd->data.id);
			}
			break;

		case CMD_LIST:
			if (cloudIst_list_vms()) {
				fprintf(stderr, "Failed to list VMs.\n");
			}
			break;

		case CMD_WAIT:
			if (cmd->data.delay > 0) {
				printf("Waiting...\n");
				struct timespec delay = {
					.tv_sec = (time_t)(cmd->data.delay / 1000U),
					.tv_nsec = (long)(cmd->data.delay % 1000U) * 1000000L
				};
				nanosleep(&delay, NULL);
			}
			break;
			
		case CMD_EMPTY:
			break;

		case CMD_HELP: 
			break;

		case CMD_INVALID:
			return 1;

		case EOC:
			return 1;

	}

	return 0;
}