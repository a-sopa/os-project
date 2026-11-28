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

void handle_client(DataCenter *dc, Registration *reg){
	int req_rx = open(reg->request_pipe_name, O_RDONLY);
	if (req_rx == -1){
		perror("ERROR: Couldn't open the request pipe");
		return;
	}

	int resp_tx = open(reg->response_pipe_name, O_WRONLY);
	if (resp_tx == -1){
		perror("ERROR: Couldn't open the response pipe");
		return;
	}

	Specs specs = {0};
	specs.result = 0;
	specs.num_servers = dc->num_servers;
	specs.ram = dc->servers[0].total.ram;
	specs.disk = dc->servers[0].total.disk;
	specs.cpus = dc->servers[0].total.cpu;
	
	if (write_all(resp_tx, &specs, sizeof(specs)) <= 0){
		perror("ERROR: Couldn't write on the response pipe");
		return;
	}

	int session_running = 1;
	char opcode;
	while (session_running && read_all(req_rx, &opcode, sizeof(opcode)) > 0){
		switch (opcode){
			case 2: //disconnect
				cloudIst_disconnect();
				session_running = 0;
				break;
			case 3: //define
				cloudIst_define();
				break;
			case 4: //reserve
				break;
			case 5: //run
				break;
			case 6: //list
				break;
		}
	}
	
	close(req_rx);
	close(resp_tx);
}



int cloudIst_connect(char const* req_pipe_path, char const* resp_pipe_path, char const* server_pipe_path, unsigned int client_id) {
	/*--------CREATING FIFOS--------*/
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
	Registration registration = {0};
	registration.opcode = 1;
	snprintf(registration.request_pipe_name, sizeof(registration.request_pipe_name), "%s", req_pipe_path);
	snprintf(registration.response_pipe_name, sizeof(registration.response_pipe_name), "%s", resp_pipe_path);
	registration.client_id = client_id;
	
	//Write the registration parameters in registration fifo
	if (write_all(server_rx, &registration, sizeof(registration)) == -1){
		perror("Error: Couldn't write in registration fifo");
		return EXIT_FAILURE;
	}
	close(server_rx);

	/*--------OPEN CLIENT FIFOS--------*/
	int request_tx = open(req_pipe_path, O_WRONLY); //Open the request pipe to write the request
	if (request_tx == -1){
		perror("ERROR: Couldn't open request pipe to write");
		return EXIT_FAILURE;
	}

	int response_rx = open(resp_pipe_path, O_RDONLY); //Open the response pipe to read the response
	if (response_rx == -1){
		perror("ERROR: Couldn't open the response pipe to read");
		return EXIT_FAILURE;
	}

	/*--------READ RESPONSE FIFOS--------*/
	Specs specs;
	if (read_all(response_rx, &specs, sizeof(specs)) == -1){
		perror("ERROR: Couldn't read from response pipe");
		return EXIT_FAILURE;
	}

	//Fill the attributes
	size_t num_servers = specs.num_servers;
	size_t ram = specs.ram;
	size_t disk = specs.disk;
	double cpus = specs.cpus;

	printf("%ld %ld %ld %f", num_servers, ram, disk, cpus); //TESTE

	//Print server's specifications to stdout
	pretty_print_cloud_specs(num_servers, ram, disk, cpus);
	return 0;
}


int cloudIst_disconnect(void){
	//TODO close pipes
	printf("Implement me pls\n");
	return 0;
}

int cloudIst_define(VMType vm_type) {
	(void) vm_type;
	//TODO: send define command to the server (through the request pipe) and wait for the response (through the response pipe)
	printf("Implement me pls\n");
	return 0;
}

int cloudIst_reserve(Reservation reservation) {
	(void) reservation;
	//TODO: send reserve command to the server (through the request pipe) and wait for the response (through the response pipe)
	printf("Implement me pls\n");
	return 0;
}

int cloudIst_run(char *reservation_id) {
	(void) reservation_id;
	//TODO: send run/arranca command to the server (through the request pipe) and wait for the response (through the response pipe)
	printf("Implement me pls\n");
	return 0;
}

int cloudIst_list_vms() {
	//TODO: send List command to the server (through the request pipe) and wait for the response (through the response pipe)
	printf("Implement me pls\n");

	//TODO: dont forget to print output to stdout using the format from function print_vm()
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
			} else {
				printf("show list");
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